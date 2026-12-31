/* Headless RSX backend for the processor benchmark: it takes every draw and draws
 * nothing. The guest code, the command walker and the sound run as in the game; the cost
 * of the Vulkan backend is not in the numbers. */
#include "display_clock.h"
#include "nx_platform.h"
#include "rsx_commands.h"
#include <stdarg.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern unsigned cellGcm_flip_request_count(void);

static u32 s_draws, s_vertices, s_binds, s_clears;
static u64 s_first_tick, s_last_tick, s_last_report, s_last_cpu;
static unsigned s_frames, s_total;
static float s_times[240];
static FILE* s_csv;
static char s_csv_text[1 << 18];
static unsigned s_csv_used;
volatile unsigned nx_bench_flip, nx_bench_fps10;

#ifndef NX_GPU
static void clear(void* u, u32 f, u32 c, float d, u8 s) { (void)u; (void)f; (void)c; (void)d; (void)s; ++s_clears; }
static void draw(void* u, u32 p, u32 a, u32 n) { (void)u; (void)p; (void)a; ++s_draws; s_vertices += n; }
static void bind(void* u, u32 i, const rsx_texture_state* t) { (void)u; (void)i; (void)t; ++s_binds; }
static int report(void* u, u32 m, u32 a, u64* t, u32* v)
{
    (void)u; (void)m; (void)a;
    if (t) *t = nx_now_ns();
    if (v) *v = 1;
    return 1;
}
static int submit(void* u) { (void)u; return 1; }
static int zcull(void* u, u32 i, const CellGcmZcullInfo* z) { (void)u; (void)i; (void)z; return 1; }
static int tile(void* u, u32 i, const CellGcmTileInfo* a, const CellGcmTileInfo* b) { (void)u; (void)i; (void)a; (void)b; return 1; }
static rsx_backend s_backend = { .clear = clear, .draw_arrays = draw, .draw_indexed = draw, .bind_texture = bind,
                                 .report = report, .submit = submit, .set_zcull = zcull, .set_tile = tile };

/* Tile changes are asked of the draw engine, which has no GPU backend here. No pixel is
 * ever written, so there is nothing to convert. (Linked with --wrap.) */
int __wrap_rsx_draw_engine_tile_transition(u32 i, const CellGcmTileInfo* a, const CellGcmTileInfo* b, u32 at, u32 size)
{ (void)i; (void)a; (void)b; (void)at; (void)size; return 1; }

#endif
static int order(const void* a, const void* b) { const float x = *(const float*)a, y = *(const float*)b; return (x > y) - (x < y); }

static void open_csv(void)
{
    const char* path = getenv("NX_BENCH_CSV");
    if (path && (s_csv = fopen(path, "w"))) {
        setvbuf(s_csv, NULL, _IOFBF, 1 << 16);
        fprintf(s_csv, "flip,frames,wall_ms,cpu_ms,p50_ms,p95_ms,max_ms,draws,vertices,texture_binds\n");
    }
}

#ifndef NX_GPU
int rsx_null_backend_init(u32 w, u32 h, const char* title)
{
    (void)title;
    open_csv();
    rsx_set_backend(&s_backend);
    fprintf(stderr, "[bench] counting backend %ux%u\n", w, h);
    return 0;
}
int rsx_null_backend_pump_messages(void) { return 0; }
void rsx_null_backend_shutdown(void) { rsx_set_backend(NULL); }

#endif

/* NX_FRAMES=<file>: one line for every frame shown -- step of the game, milliseconds, draws,
 * and processor time of the busy threads since the frame before. Kept in memory, written at
 * the end. gpu_w: time the thread that shows the picture was held in the driver by the GPU or
 * the screen. */
enum { FRAME_THREADS = 5, FRAMES = 40000 };
#ifdef NX_GPU
uint64_t nx_vk_wait_ticks(void);
#else
static uint64_t nx_vk_wait_ticks(void) { return 0; }
#endif
typedef struct { u32 step; u64 at, refresh; float ms, gpu_w; u16 draws, cpu[FRAME_THREADS], wait[FRAME_THREADS]; } frame_line;
static frame_line* s_lines;
static unsigned s_lines_count;
static void frame_line_add(float ms, unsigned draws)
{
    static const char* const names[FRAME_THREADS] = { "ppu main", "DRAW_THREAD", "video clock", "spu ", "_cellsurMixer" };
    static int on = -1;
    static u64 before[FRAME_THREADS], slept[FRAME_THREADS];
    if (on < 0) { on = getenv("NX_FRAMES") != NULL; if (on && !(s_lines = malloc(FRAMES * sizeof *s_lines))) on = 0; }
    if (!on || s_lines_count == FRAMES) return;
    frame_line* l = &s_lines[s_lines_count++];
    u64 now[FRAME_THREADS], rest[FRAME_THREADS];
    nx_threads_named(names, now, rest, FRAME_THREADS);
    { uint64_t n; l->at = nx_now_ns(); l->refresh = display_clock_last(&n); }
    l->step = cellGcm_flip_request_count(); l->ms = ms; l->draws = (u16)draws;
    static u64 driver; const u64 held = nx_vk_wait_ticks(); l->gpu_w = (float)(held - driver) / 19200.0f; driver = held;
    for (int i = 0; i < FRAME_THREADS; ++i) { const u64 d = (now[i] - before[i]) / 10000; l->cpu[i] = (u16)(d > 65535 ? 65535 : d); before[i] = now[i]; const u64 w = (rest[i] - slept[i]) / 10000; l->wait[i] = (u16)(w > 65535 ? 65535 : w); slept[i] = rest[i]; }
}
void nx_timeline_save(void);
void nx_timeline_shown(void);
void nx_frames_save(void)
{
    nx_timeline_save();
    if (s_csv) { fwrite(s_csv_text, 1, s_csv_used, s_csv); fclose(s_csv); s_csv = NULL; }
    FILE* f = s_lines_count ? fopen(getenv("NX_FRAMES"), "w") : NULL;
    if (!f) return;
    fprintf(f, "step,ms,draws,main,draw,video,spu,mixer,main_w,draw_w,video_w,spu_w,mixer_w,gpu_w,at_us,refresh_us\n");
    for (unsigned i = 0; i < s_lines_count; ++i) {
        const frame_line* l = &s_lines[i];
        fprintf(f, "%u,%.2f,%u", l->step, l->ms, l->draws);
        for (int k = 0; k < FRAME_THREADS; ++k) fprintf(f, ",%.2f", l->cpu[k] / 100.0);
        for (int k = 0; k < FRAME_THREADS; ++k) fprintf(f, ",%.2f", l->wait[k] / 100.0);
        fprintf(f, ",%.2f,%llu,%llu\n", l->gpu_w, (unsigned long long)(l->at / 1000), (unsigned long long)(l->refresh / 1000));
    }
    fclose(f);
}
static u32 s_frame_draws;
static void frame_shown(void)
{
    const u64 now = nx_now_ns();
    if (s_first_tick) frame_line_add((float)(now - s_last_tick) / 1e6f, s_frame_draws);
    if (!s_first_tick) { s_first_tick = s_last_report = now; s_last_cpu = nx_threads_cpu_ns(); }
    else if (s_frames < 240) s_times[s_frames++] = (float)(now - s_last_tick) / 1e6f;
    s_last_tick = now;
    nx_timeline_shown();
    { extern volatile u64 nx_shown_at; nx_shown_at = now; }
    ++s_total;
    const double wall = (double)(now - s_last_report) / 1e6;
    if (wall < 1000.0 || !s_frames) return;
    const u64 cpu = nx_threads_cpu_ns();
    qsort(s_times, s_frames, sizeof *s_times, order);
    const double cpu_ms = (double)(cpu - s_last_cpu) / 1e6;
    const unsigned flip = cellGcm_flip_request_count();
    const float p50 = s_times[s_frames / 2], p95 = s_times[s_frames * 95 / 100], top = s_times[s_frames - 1];
    fprintf(stderr, "[bench] flip=%u fps=%.1f cpu_ms_per_frame=%.2f p50=%.2f p95=%.2f max=%.2f draws=%u vertices=%u binds=%u clears=%u\n",
            flip, s_frames * 1000.0 / wall, cpu_ms / s_frames, p50, p95, top, s_draws / s_frames, s_vertices / s_frames,
            s_binds / s_frames, s_clears / s_frames);
    if (s_csv) {
        /* Kept until the end: written to the card once a second from here, on the thread that
         * shows the picture, it held that thread for up to a second now and then. */
        if (s_csv_used < sizeof s_csv_text - 200)
            s_csv_used += (unsigned)snprintf(s_csv_text + s_csv_used, 200, "%u,%u,%.2f,%.2f,%.3f,%.3f,%.3f,%u,%u,%u\n", flip, s_frames, wall, cpu_ms, p50, p95, top, s_draws, s_vertices, s_binds);
    }
    nx_bench_flip = flip; nx_bench_fps10 = (unsigned)(s_frames * 10000.0 / wall);
    nx_threads_report(s_frames);
    if (s_total % 600 < s_frames) nx_memory_report();
    s_frames = s_draws = s_vertices = s_binds = s_clears = 0;
    s_last_cpu = cpu; s_last_report = now;
}
#ifdef NX_GPU
/* The game with its renderer: the same figures, taken when a frame has been presented. */
void __real_rsx_vulkan_backend_present(void);
void __wrap_rsx_vulkan_backend_present(void)
{
    static int open;
    extern volatile unsigned ps3_rsx_last_frame_draws;
    if (!open) { open = 1; open_csv(); }
    __real_rsx_vulkan_backend_present();
    s_draws += s_frame_draws = ps3_rsx_last_frame_draws;
    frame_shown();
}
#else
void rsx_null_backend_present(void) { frame_shown(); }
u32 rsx_null_backend_debug_color(void) { return 0; }
u32 rsx_null_backend_readback_center(void) { return 0; }
u32 rsx_null_backend_guest_draws(void) { return s_draws; }
void* rsx_null_backend_get_hwnd(void) { return NULL; }
void rsx_null_backend_suppress_present(int on) { (void)on; }
void rsx_vulkan_backend_flush_pipeline_cache(void) { }
#endif

/* A recording counts simulation steps, not flips: the game runs at a constant speed, so
 * the step is what decides where the player is, however many frames were shown. With
 * flips every change in speed played a different level. */
static volatile unsigned s_steps, s_held;
static int recording(void)       /* 1: a player is being recorded, 2: a recording is being played */
{
    static int on = -1;
    if (on < 0) { const char *r = getenv("PAD_REPLAY"), *w = getenv("PAD_RECORD"); on = r && *r ? 2 : w && *w ? 1 : 0; }
    return on;
}
struct ppu_context;
extern unsigned char* vm_base;
static int guest_s32(u32 at) { u32 v; memcpy(&v, vm_base + at, 4); return (int)__builtin_bswap32(v); }

/* Loading takes a different number of steps every time. A stage begins, for a recording, when
 * the game first places its view on it (000C2E6C, once for each step inside a stage). The
 * recording notes that step as "# stage N"; playing it back waits there, or skips ahead. */
static char* s_text;
static size_t s_used, s_saved;
static pthread_mutex_t s_text_lock = PTHREAD_MUTEX_INITIALIZER;
#define TEXT_ROOM (8u << 20)
static void note(const char* format, ...) __attribute__((format(printf, 1, 2)));
static void note(const char* format, ...)
{
    va_list a;
    pthread_mutex_lock(&s_text_lock);
    if (!s_text) s_text = malloc(TEXT_ROOM);
    if (s_text && s_used + 128 < TEXT_ROOM) { va_start(a, format); s_used += (size_t)vsnprintf(s_text + s_used, 128, format, a); va_end(a); }
    pthread_mutex_unlock(&s_text_lock);
}
void nx_record_sample(unsigned step, unsigned buttons, unsigned lx, unsigned ly, unsigned rx, unsigned ry) { note("%u 0x%04X %u %u %u %u\n", step, buttons, lx, ly, rx, ry); }
/* 1: what the pad call has just written down is what the game gets; it does not ask again. */
int nx_recording(void) { return recording() == 1; }
/* An earlier recording is never written over: play.rec, then play-2.rec, play-3.rec ... */
static const char* record_path(void)
{
    static char path[256];
    if (path[0]) return path;
    const char* const want = getenv("PAD_RECORD");
    const char* const dot = strrchr(want, '.');
    const int stem = dot && !strchr(dot, '/') ? (int)(dot - want) : (int)strlen(want);
    snprintf(path, sizeof path, "%s", want);
    for (int i = 2; i < 1000 && !access(path, F_OK); ++i) snprintf(path, sizeof path, "%.*s-%d%s", stem, want, i, want + stem);
    fprintf(stderr, "[bench] recording to %s\n", path);
    return path;
}
/* From the main loop, so that the card never makes the game wait. */
void nx_record_save(void)
{
    if (recording() != 1) return;
    pthread_mutex_lock(&s_text_lock);
    const size_t end = s_used;                      /* whole lines */
    pthread_mutex_unlock(&s_text_lock);
    if (s_saved == end) return;
    FILE* f = fopen(record_path(), "ab");
    if (!f) return;
    fseek(f, 0, SEEK_END);
    const long at = ftell(f);
    const int ok = fwrite(s_text + s_saved, 1, end - s_saved, f) == end - s_saved;
    if (!fclose(f) && ok) s_saved = end;
    else if (at >= 0) truncate(record_path(), at);       /* half a piece: again, whole, next time */
}
static unsigned s_marks[64], s_marks_count, s_mark;
static void read_marks(void)
{
    static int done;
    char line[128];
    if (done) return;
    done = 1;
    FILE* f = fopen(getenv("PAD_REPLAY"), "r");
    while (f && fgets(line, sizeof line, f)) if (s_marks_count < 64 && sscanf(line, "# stage %u", &s_marks[s_marks_count]) == 1) ++s_marks_count;
    if (f) fclose(f);
}
/* LAB_HOLD=STEP,STEP,...: a replay stops for 12 seconds at each of these steps, so that two programs can be photographed at the same one. */
static void lab_hold(void)
{
    static const char* next; static int asked; if (!asked) { asked = 1; next = getenv("LAB_HOLD"); }
    if (!next || !*next || recording() != 2) return;
    char* end; const unsigned at = (unsigned)strtoul(next, &end, 10);
    if ((int)(s_steps - s_held) < (int)at) return;      /* s_held is below zero after lab_goto */
    next = *end == ',' ? end + 1 : NULL;
    fprintf(stderr, "[hold] step %u\n", s_steps - s_held);
    struct timespec t = { 12, 0 }; nanosleep(&t, NULL);
}

#include "lab_goto.h"                    /* LAB_GOTO: a replay goes straight to the final boss */
/* Steps inside a stage, for whoever wants to know that one is being played. */
volatile unsigned nx_stage_steps;
void __real_sonic4_uw_000C2E6C(struct ppu_context*, void (*)(struct ppu_context*));
void __wrap_sonic4_uw_000C2E6C(struct ppu_context* ctx, void (*original)(struct ppu_context*))
{
    static unsigned last;
    const int mode = recording();
    ++nx_stage_steps;
    if (mode) {
        if (!last || s_steps - last > 60) {
            if (mode == 1) note("# stage %u\n", s_steps);
            else if (s_mark < s_marks_count) { s_held = s_steps - s_marks[s_mark]; ++s_mark; }
            fprintf(stderr, "[bench] stage begins: step %u, recording at %u\n", s_steps, s_steps - s_held);
        }
        last = s_steps;
    }
    __real_sonic4_uw_000C2E6C(ctx, original);
    if (mode == 2) lab_goto();
    /* Where the view is: two runs that play the same game have the same numbers. */
    static unsigned told = ~0u;             /* the count stands still while lab_goto holds the player */
    if (mode && (s_steps - s_held) % 30 == 0 && told != s_steps - s_held && (told = s_steps - s_held, 1)) fprintf(stderr, "[track] %u %d %d\n", s_steps - s_held, guest_s32(0x003C4EA8 + 0x5C) >> 12, guest_s32(0x003C4EA8 + 0x60) >> 12);
}
void __real_sonic4_uw_00149468(struct ppu_context*, void (*)(struct ppu_context*));
void __wrap_sonic4_uw_00149468(struct ppu_context* ctx, void (*original)(struct ppu_context*))
{
    lab_hold();
    s_steps++;
    if (recording() == 2) {
        read_marks();
        if (s_mark < s_marks_count && s_steps - s_held > s_marks[s_mark]) ++s_held;
    }
    __real_sonic4_uw_00149468(ctx, original);
}
u32 __real_cellGcm_flip_request_count(void);
u32 __wrap_cellGcm_flip_request_count(void) { return recording() ? s_steps - s_held : __real_cellGcm_flip_request_count(); }
#ifndef NX_GPU
volatile unsigned nx_target_changes;       /* nx_window.c has it in the game */
#endif
