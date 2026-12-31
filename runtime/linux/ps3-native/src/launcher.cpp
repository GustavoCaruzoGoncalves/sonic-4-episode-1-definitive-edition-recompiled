/*
 * ps3-native -- Linux launcher for Sonic 4 Episode I Recompiled
 *
 * Entry point for the native Linux build. Follows the ps3recomp project
 * template (templates/project/main.cpp) adapted for Linux:
 *
 *   - Flat guest VM via guest_arena.h (4 GB aligned)
 *   - Win32-compat shims via win32_compat.h (pthreads, Sleep, etc.)
 *   - Vulkan RSX backend selected via PS3RECOMP_RSX_VULKAN compile definition
 *   - 60 Hz frame clock driving cellGcmTickVBlank/TickFlip + FIFO drain
 *
 * Build: ninja -C build/linux-release ps3-native
 * Run:   ./ps3-native /path/to/boot.elf
 */

#include "../frame_timing/frame_clock.h"
#include "../graphics_settings/graphics_settings.h"
#include "launcher_config.h"

/* The lifter's generated header -- ppu_context, PPU_FENCE, vm_* accessors. */
#include "ppu_recomp.h"

/* Win32 names shimmed over pthreads/mmap on Linux. */
#include "win32_compat.h"

/* Optional port extensions. */
#include "port_extension.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <time.h>

/* The 4 GB aligned guest arena -- only on non-Windows. */
#ifndef _WIN32
#include "guest_arena.h"
#endif

/* ========================================================================
 * External symbols from ps3recomp runtime
 * ======================================================================== */
extern "C" {
uint32_t ppu_load_elf(const char* path);           /* ELF -> guest RAM */
void     ppu_recomp_register(void);                /* lifted table -> addr map */
void     ppu_hle_init(void);                       /* firmware NID -> HLE */
void     ppu_sysprx_register(void);                /* boot-critical CRT */
void     ppu_fs_register(void);                    /* cellFs over game dir */
void     lv2_init_syscalls(void);                  /* lv2 syscall table */
int      ppu_run(uint32_t entry_opd, uint32_t stack_top);

void     ps3_load_prx_modules(void);               /* lifted system PRX */
extern const char* ppu_vfs_root;                       /* PS3 mount -> host dir */
void     ps3_host_quit(const char* why);            /* quit -> exit */

extern "C" void ps3_extra_memory(uint32_t local_bytes);  /* cellGcmSys.c */
uint8_t* vm_base = nullptr;                          /* flat guest VM base */
extern uint32_t ppu_vm_size;                        /* OOB guard size */

/* Guest-callback dispatch */
typedef void (*ps3_guest_caller_fn)(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                                    uint64_t, uint64_t, uint64_t, uint64_t);
extern ps3_guest_caller_fn g_ps3_guest_caller;
uint64_t ppu_guest_call(uint32_t, uint64_t, uint64_t, uint64_t, uint64_t,
                        uint64_t, uint64_t, uint64_t, uint64_t);

/* GCM frame clock */
void     cellGcmTickVBlank(void);
void     cellGcmTickFlip(void);
int      cellGcm_take_flip_pending(void);
int      cellGcm_has_flip_pending(void);
void     cellGcm_rsx_process_fifo(void);
void     ppu_thread_where(void);
void*    cellGcm_fifo_kick_event(void);
unsigned cellGcm_flip_request_count(void);

/* RSX backends. Vulkan is the Linux default. OpenGL is compiled in only when
 * PS3RECOMP_RSX_OPENGL is set. An explicit request for a backend that was not
 * linked is fatal: this process does not switch to another backend. */
extern "C" int  rsx_vulkan_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_vulkan_backend_present(void);
extern "C" int  rsx_vulkan_backend_pump_messages(void);
#if defined(PS3RECOMP_RSX_OPENGL)
extern "C" int  rsx_opengl_backend_init(uint32_t w, uint32_t h, const char* title);
extern "C" void rsx_opengl_backend_present(void);
extern "C" int  rsx_opengl_backend_pump_messages(void);
#endif

static int gfx_eq_ci(const char* a, const char* b)
{
    for (; *a && *b; ++a, ++b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return 0;
    }
    return *a == 0 && *b == 0;
}

/* 0 = Vulkan, 1 = OpenGL, -1 = refused. */
static int gfx_select(void)
{
    const char* e = getenv("PS3RECOMP_GRAPHICS_BACKEND");
    if (!e || !*e || gfx_eq_ci(e, "vulkan")) return 0;
    if (gfx_eq_ci(e, "opengl") || gfx_eq_ci(e, "gl")) {
#if defined(PS3RECOMP_RSX_OPENGL)
        return 1;
#else
        fprintf(stderr, "[rsx] FATAL: OpenGL was requested but this binary has no OpenGL RSX backend. No fallback.\n");
        return -1;
#endif
    }
    fprintf(stderr, "[rsx] FATAL: unknown graphics backend \"%s\". No fallback.\n", e);
    return -1;
}

static const char* gfx_name(int which)
{
    return which == 1 ? "OpenGL" : "Vulkan";
}

static int gfx_init(int which, uint32_t w, uint32_t h, const char* title)
{
    fprintf(stderr, "[rsx] selected backend: %s (%ux%u)\n", gfx_name(which), w, h);
#if defined(PS3RECOMP_RSX_OPENGL)
    if (which == 1) return rsx_opengl_backend_init(w, h, title);
#else
    (void)which;
#endif
    return rsx_vulkan_backend_init(w, h, title);
}

static void gfx_present(int which)
{
#if defined(PS3RECOMP_RSX_OPENGL)
    if (which == 1) { rsx_opengl_backend_present(); return; }
#else
    (void)which;
#endif
    rsx_vulkan_backend_present();
}

static int gfx_pump(int which)
{
#if defined(PS3RECOMP_RSX_OPENGL)
    if (which == 1) return rsx_opengl_backend_pump_messages();
#else
    (void)which;
#endif
    return rsx_vulkan_backend_pump_messages();
}

static uint32_t gfx_env_u32(const char* name, uint32_t fallback)
{
    const char* v = getenv(name);
    if (!v || !*v) return fallback;
    char* end = nullptr;
    unsigned long n = strtoul(v, &end, 10);
    if (end == v || n < 16 || n > 16384) return fallback;
    return (uint32_t)n;
}

/* Stack info */
extern uint32_t g_ppu_main_stack_addr;
extern uint32_t g_ppu_main_stack_size;

/* Process exit status */
extern int     g_sys_process_exit_called;
extern int32_t g_sys_process_exit_code;
}

/* ========================================================================
 * Constants
 * ======================================================================== */
#define VM_SIZE      0x100010000ull   /* full 32-bit guest space + 64K guard */
#define STACK_TOP    0x0FF00000u      /* main-thread stack */
#define STACK_SIZE   0x00100000u      /* 1 MB main stack */
#define WINDOW_WIDTH 1280
#define WINDOW_HEIGHT 720

/* ========================================================================
 * Guest VM allocation (Linux)
 * ======================================================================== */

static bool alloc_guest_vm(void)
{
    /* Room for the larger textures of mods (docs/MODS.md). */
    if (const char* mb = getenv("SONIC4_VIDEO_MB")) ps3_extra_memory((uint32_t)atoi(mb) << 20);
    /* Map the full 4 GB guest address space. guest_arena_map handles lazy
     * page backing on Linux. It must be 4 GB aligned so the HLE's truncation
     * of host pointers to 32 bits gives valid guest addresses. */
    vm_base = guest_arena_map(VM_SIZE);
    ppu_vm_size = 0;
    if (vm_base && ((uintptr_t)vm_base & 0xFFFFFFFFu)) {
        fprintf(stderr, "[boot] ERROR: guest arena at %p is not 4 GB aligned\n",
                (void*)vm_base);
        guest_arena_unmap(vm_base, VM_SIZE);
        vm_base = nullptr;
    }
    if (!vm_base) {
        fprintf(stderr, "[boot] ERROR: could not allocate guest VM\n");
        return false;
    }
    fprintf(stderr, "[boot] guest VM: %p -- 0x%llX bytes\n",
            (void*)vm_base, (unsigned long long)VM_SIZE);
    return true;
}

/* ========================================================================
 * VFS root derivation
 * ======================================================================== */

static void derive_vfs_root(const char* eboot_path)
{
    const char* env = getenv("PS3_VFS_ROOT");
    if (env && *env) {
        ppu_vfs_root = env;
        return;
    }

    /* From <root>/PS3_GAME/USRDIR/EBOOT.elf strip three components. */
    char buf[4096];
    snprintf(buf, sizeof(buf), "%s", eboot_path);
    for (char* p = buf; *p; p++) if (*p == '\\') *p = '/';
    for (int i = 0; i < 3; i++) {
        char* s = strrchr(buf, '/');
        if (s) *s = 0;
    }
    if (!buf[0]) strcpy(buf, ".");
    ppu_vfs_root = strdup(buf);
}

/* ========================================================================
 * Frame clock (60 Hz)
 * ======================================================================== */

static volatile LONG g_frames_presented = 0;
static volatile int  g_video_ready = -1;

extern "C" int ppu_host_video_state(void)
{
    return __atomic_load_n(&g_video_ready, __ATOMIC_ACQUIRE);
}

static int g_gfx_which = 0;

static void present_guest_frame(void)
{
    gfx_present(g_gfx_which);
    InterlockedIncrement(&g_frames_presented);
}

static unsigned g_last_flip_count = 0;

static uint64_t mono_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void frame_clock_body(void)
{
    const char* title = getenv("PS3_TITLE");
    if (!title || !*title) title = PS3_GAME_TITLE;

    g_gfx_which = gfx_select();
    if (g_gfx_which < 0) {
        ps3_host_quit("graphics backend refused");
        return;
    }
    uint32_t width = gfx_env_u32(
        g_gfx_which == 1 ? "PS3RECOMP_GL_WIDTH" : "PS3RECOMP_VK_WIDTH", WINDOW_WIDTH);
    uint32_t height = gfx_env_u32(
        g_gfx_which == 1 ? "PS3RECOMP_GL_HEIGHT" : "PS3RECOMP_VK_HEIGHT", WINDOW_HEIGHT);

    int rsx_ok = (gfx_init(g_gfx_which, width, height, title) == 0);
    __atomic_store_n(&g_video_ready, rsx_ok ? 1 : 0, __ATOMIC_RELEASE);
    fprintf(stderr, "[rsx] %s backend init %s\n", gfx_name(g_gfx_which), rsx_ok ? "OK" : "FAILED");
    if (!rsx_ok) {
        fprintf(stderr, "[rsx] FATAL: %s init failed. No fallback.\n", gfx_name(g_gfx_which));
        ps3_host_quit("graphics backend init failed");
        return;
    }

    /* Parse PS3_FRAME_WAIT:
     *   - unset / "0" : high-resolution 59.94 Hz event-driven wait
     *   - "coarse"    : 4 ms coarse wait (Windows parity diagnostic)
     *   - "<1..100>"  : extra milliseconds between presents; the vblank and the
     *                   simulation keep their speed (frame_clock_present_period) */
    int frame_wait_coarse = gfx_live(GFX_FRAME_WAIT) < 0;

    int thread_where_log = 0;
    if (const char* tw = getenv("PS3_THREAD_WHERE")) {
        thread_where_log = (*tw && *tw != '0') ? 1 : 0;
    }

    /* Linux has no CreateWaitableTimerExW. The Win32 shim's waitable timer is
     * the high-resolution wait used by the rest of this runtime. */
    HANDLE frame_timer = frame_wait_coarse
        ? NULL
        : CreateWaitableTimerA(NULL, FALSE, NULL);
    if (!frame_timer) frame_wait_coarse = 1;

    /* 60000/1001 Hz, the same period the Windows strict video clock uses.
     * One vblank, one flip completion and one FIFO drain per edge. */
    fprintf(stderr, "[video] frame wait %s (59.94 Hz, extra_wait_ms=%llu)\n",
            frame_wait_coarse ? "coarse" : "high-resolution",
            (unsigned long long)(gfx_live(GFX_FRAME_WAIT) > 0 ? gfx_live(GFX_FRAME_WAIT) : 0));
    const uint64_t period_ns = 1000000000ull * 1001ull / 60000ull;
    uint64_t epoch = mono_ns();
    uint64_t ordinal = 0;
    unsigned fired_total = 0;
    bool shutting_down = false;
    /* PS3RECOMP_FPS_LIMIT other than 60: flips complete on a clock of their
     * own, or as soon as they are drawn when unlimited (the edge below is then
     * only a fallback). The vblank stays at 59.94 Hz and the simulation has its
     * own clock (runtime/common/frame_timing), so neither changes speed. */
    unsigned present_fps = frame_clock_present_fps();
    uint64_t present_ns = frame_clock_present_period(present_fps, gfx_live(GFX_FRAME_WAIT));
    bool unlimited = !present_ns && present_fps == FRAME_CLOCK_UNLIMITED;
    uint64_t next_present = 0;

    for (;;) {
        /* Both can change while the game runs (graphics_settings.h). */
        gfx_live_poll();
        present_fps = frame_clock_present_fps();
        const uint64_t period_now = frame_clock_present_period(present_fps, gfx_live(GFX_FRAME_WAIT));
        if (period_now != present_ns) { present_ns = period_now; next_present = 0; }
        unlimited = !present_ns && present_fps == FRAME_CLOCK_UNLIMITED;
        const uint64_t now = mono_ns();
        uint64_t next_edge = epoch + (ordinal + 1ull) * period_ns;
        if (present_ns && next_present && next_present < next_edge) next_edge = next_present;
        if (unlimited && cellGcm_has_flip_pending()) next_edge = now;
        int kicked = 0;
        if (now < next_edge) {
            HANDLE kick = (!cellGcm_has_flip_pending())
                ? (HANDLE)cellGcm_fifo_kick_event()
                : NULL;
            if (frame_wait_coarse) {
                if (kick) {
                    if (WaitForSingleObject(kick, 4) == WAIT_OBJECT_0) kicked = 1;
                } else {
                    Sleep(4);
                }
            } else {
                uint64_t remain_ns = next_edge - now;
                LARGE_INTEGER due;
                /* Negative 100-ns relative units for SetWaitableTimer */
                due.QuadPart = -(LONGLONG)((remain_ns + 99ull) / 100ull);
                if (due.QuadPart == 0) due.QuadPart = -1;
                SetWaitableTimer(frame_timer, &due, 0, NULL, NULL, FALSE);
                HANDLE hs[2] = { frame_timer, kick };
                DWORD wr = WaitForMultipleObjects(kick ? 2u : 1u, hs, FALSE, 35);
                if (kick && wr == WAIT_OBJECT_0 + 1) {
                    kicked = 1;
                }
            }
        }

        /* A fence wait may wake the walker between vblanks. That drain must
         * not also complete a flip: the guest frame stays on the edge below.
         * Keep draining during window-close shutdown so DRAW_THREAD finishes
         * its final fence/label wait cleanly instead of hanging thread_join. */
        static uint64_t pending_kick_us = 0;
        if (kicked && (rsx_ok || shutting_down) && !cellGcm_has_flip_pending()) {
            const uint64_t kick_t0 = mono_ns();
            cellGcm_rsx_process_fifo();
            pending_kick_us += (mono_ns() - kick_t0) / 1000ull;
        }

        if ((rsx_ok || shutting_down) && (unlimited ? cellGcm_has_flip_pending() != 0
                : present_ns && frame_clock_present_due(&next_present, mono_ns(), present_ns))) {
            if (cellGcm_take_flip_pending() && rsx_ok) {
                present_guest_frame();
                g_last_flip_count = cellGcm_flip_request_count();
            }
            cellGcmTickFlip();
            cellGcm_rsx_process_fifo();
        }

        if (mono_ns() >= epoch + (ordinal + 1ull) * period_ns) {
            const uint64_t edge_ns = mono_ns();
            cellGcmTickVBlank();
            const uint64_t present_begin = mono_ns();
            int presented = 0;
            if (present_ns) {
                /* Handled by the present clock above. */
            } else if (rsx_ok && cellGcm_take_flip_pending()) {
                present_guest_frame();
                presented = 1;
                g_last_flip_count = cellGcm_flip_request_count();
            } else if (shutting_down) {
                (void)cellGcm_take_flip_pending();
            }
            const uint64_t present_end = mono_ns();
            if (!present_ns) {
                cellGcmTickFlip();
                if (rsx_ok || shutting_down) cellGcm_rsx_process_fifo();
            }
            const uint64_t drain_end = mono_ns();
            static uint64_t prev_edge_ns = 0;
            static uint64_t pending_pump_us = 0;
            static uint64_t pending_poll_us = 0;
            const uint64_t gap_us = prev_edge_ns ? (edge_ns - prev_edge_ns) / 1000ull : 0;
            prev_edge_ns = edge_ns;
            /* Same columns as the Windows Sonic framelog, so present and
             * drain costs can be compared edge by edge. */
            { static FILE* fl = (FILE*)-1;
              if (fl == (FILE*)-1) {
                  const char* e = getenv("PS3_FRAMELOG");
                  fl = (e && *e) ? fopen(e, "w") : NULL;
                  if (fl) {
                      setvbuf(fl, NULL, _IOFBF, 1 << 16);
                      fprintf(fl, "edge_us presented present_us drain_us\n");
                  }
              }
              if (fl) {
                  static unsigned lines;
                  fprintf(fl, "%llu %d %llu %llu\n",
                          (unsigned long long)(edge_ns / 1000ull), presented,
                          (unsigned long long)((present_end - present_begin) / 1000ull),
                          (unsigned long long)((drain_end - present_end) / 1000ull));
                  if ((++lines % 120u) == 0u) fflush(fl);
              } }
            { static int cost = -1; static double present_ms, drain_ms;
              static unsigned cost_n, slow16, slow20, slow25;
              if (cost < 0) {
                  const char* e = getenv(g_gfx_which == 1 ? "PS3RECOMP_GL_FPS" : "PS3RECOMP_VK_FPS");
                  if (!e || !*e) e = getenv("PS3RECOMP_VK_FPS");
                  cost = (e && *e && *e != '0') ? 1 : 0;
              }
              if (cost) {
                  double pms = (double)(present_end - present_begin) / 1e6;
                  double dms = (double)(drain_end - present_end) / 1e6;
                  if (presented) present_ms += pms;
                  drain_ms += dms;
                  double both = (presented ? pms : 0) + dms;
                  if (both > 16.67) slow16++;
                  if (both > 20.0) slow20++;
                  if (both > 25.0) slow25++;
                  if ((++cost_n % 60u) == 0u) {
                      fprintf(stderr, "[frame-cost] edges=%u present_ms=%.2f drain_ms=%.2f slow16=%u slow20=%u slow25=%u\n",
                              cost_n, present_ms / 60.0, drain_ms / 60.0, slow16, slow20, slow25);
                      present_ms = drain_ms = 0;
                      slow16 = slow20 = slow25 = 0;
                  }
              } }
            ordinal++;
            fired_total++;
            if ((fired_total % 60u) == 0u)
                fprintf(stderr, "[video] edges=%u presents=%ld\n",
                        fired_total, (long)g_frames_presented);
            if (thread_where_log && (fired_total % 120u) == 0u)
                ppu_thread_where();

            const uint64_t after = mono_ns();
            const uint64_t due = epoch + ordinal * period_ns;
            /* Skip whole periods only: the edges keep their phase, which the
             * simulation clock follows. */
            if (after > due + period_ns)
                epoch += (after - due) / period_ns * period_ns;

            static int gap_on = -1;
            if (gap_on < 0) {
                const char* e = getenv("PS3RECOMP_FRAME_GAP");
                gap_on = (e && e[0] == '1') ? 1 : 0;
            }
            const uint64_t poll_t0 = mono_ns();
            if (auto poll = port_extension()->frame_poll) poll();
            pending_poll_us = (mono_ns() - poll_t0) / 1000ull;
            const uint64_t pump_t0 = mono_ns();
            if (rsx_ok && gfx_pump(g_gfx_which) != 0) {
                rsx_ok = 0;
                shutting_down = true;
                ps3_host_quit("window closed");
            }
            pending_pump_us = (mono_ns() - pump_t0) / 1000ull;
            if (gap_on && gap_us > 25000ull) {
                fprintf(stderr,
                        "[frame-gap] gap_us=%llu present_us=%llu drain_us=%llu kick_us=%llu poll_us=%llu pump_us=%llu presented=%d\n",
                        (unsigned long long)gap_us,
                        (unsigned long long)((present_end - present_begin) / 1000ull),
                        (unsigned long long)((drain_end - present_end) / 1000ull),
                        (unsigned long long)pending_kick_us,
                        (unsigned long long)pending_poll_us,
                        (unsigned long long)pending_pump_us,
                        presented);
            }
            pending_kick_us = 0;
            continue;
        }

        if (auto poll = port_extension()->frame_poll) poll();

        if (rsx_ok && gfx_pump(g_gfx_which) != 0) {
            rsx_ok = 0;
            shutting_down = true;
            ps3_host_quit("window closed");
        }
    }
}

/* ========================================================================
 * Guest callback hook
 * ======================================================================== */

static void harness_guest_caller(uint32_t opd, uint64_t a0, uint64_t a1,
                                 uint64_t a2, uint64_t a3, uint64_t a4,
                                 uint64_t a5, uint64_t a6, uint64_t a7)
{
    ppu_guest_call(opd, a0, a1, a2, a3, a4, a5, a6, a7);
}

/* ========================================================================
 * Main
 * ======================================================================== */

static void port_extension_stop_once(void)
{
    static std::atomic<bool> stopped{false};
    if (stopped.exchange(true)) return;
    if (auto stop = port_extension()->stop) stop();
}

extern "C" unsigned ppu_boot_frames_presented(void)
{
    return (unsigned)g_frames_presented;
}

int main(int argc, char** argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <PPU ELF>\n", argv[0]);
        fprintf(stderr, "  PS3_VFS_ROOT=<game_dir>   Set game data directory\n");
        fprintf(stderr, "  PS3_TITLE=<title>         Set window title\n");
        fprintf(stderr, "  PS3RECOMP_GRAPHICS=...    vulkan|opengl|null\n");
        return 2;
    }

    setvbuf(stdout, NULL, _IONBF, 0);

    /* Refuse an unknown or unlinked backend before any guest code runs. */
    g_gfx_which = gfx_select();
    if (g_gfx_which < 0) return 1;

    printf("=== ps3-native -- Sonic 4 Episode I Recompiled ===\n");
    printf("=== %s backend ===\n", gfx_name(g_gfx_which));

    if (auto prepare = port_extension()->prepare) prepare(argv[1]);

    /* Allocate the flat guest VM. */
    if (!alloc_guest_vm()) {
        return 1;
    }

    /* Load the ELF. */
    fprintf(stderr, "[boot] loading %s\n", argv[1]);
    uint32_t entry = ppu_load_elf(argv[1]);
    if (!entry) {
        fprintf(stderr, "[boot] ERROR: ppu_load_elf failed for %s\n", argv[1]);
        return 1;
    }
    fprintf(stderr, "[boot] entry OPD: 0x%08X\n", entry);

    /* Derive VFS root from ELF path. */
    derive_vfs_root(argv[1]);
    fprintf(stderr, "[boot] VFS root: %s\n", ppu_vfs_root);

    /* Register runtime components. */
    ppu_recomp_register();
    ps3_load_prx_modules();
    ppu_hle_init();
    ppu_sysprx_register();
    ppu_fs_register();
    lv2_init_syscalls();

    fprintf(stderr, "[rsx] backend locked: %s\n", gfx_name(g_gfx_which));

    /* Start frame clock on its own thread (matches Windows CreateThread path). */
    g_ps3_guest_caller = harness_guest_caller;

    if (auto start = port_extension()->start) start(argv[1]);
    if (port_extension()->stop) std::atexit(port_extension_stop_once);

    {
        /* Create the frame clock thread with a 4 MB stack. */
        pthread_t th;
        pthread_attr_t attr;
        pthread_attr_init(&attr);
        pthread_attr_setstacksize(&attr, 4u * 1024u * 1024u);
        int err = pthread_create(&th, &attr,
            [](void*) -> void* {
                frame_clock_body();
                return nullptr;
            }, nullptr);
        pthread_attr_destroy(&attr);

        if (err != 0) {
            fprintf(stderr, "[boot] ERROR: could not start frame clock (%d)\n", err);
            return 1;
        }
    }

    /* Stack info for sys_ppu_thread_get_stack_information. */
    g_ppu_main_stack_addr = STACK_TOP - STACK_SIZE;
    g_ppu_main_stack_size = STACK_SIZE;

    fprintf(stderr, "\n[boot] dispatching entry 0x%08X (stack top 0x%08X)\n\n",
            entry, STACK_TOP);

    /* Run the guest PPU main. */
    int rc = ppu_run(entry, STACK_TOP);

    fprintf(stderr, "\n[boot] ppu_run returned %d\n", rc);
    return g_sys_process_exit_called
        ? (int)g_sys_process_exit_code
        : (rc != 0 ? rc : 0);
}
