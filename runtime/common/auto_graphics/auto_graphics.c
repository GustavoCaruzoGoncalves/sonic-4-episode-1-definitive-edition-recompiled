/* The running half of auto_graphics.h: gathers the measurements, asks the
 * controller once a second and writes the report from a thread of its own. */
#include "auto_graphics.h"
#include "auto_bench.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
static SRWLOCK s_lock = SRWLOCK_INIT;
#define LOCK()   AcquireSRWLockExclusive(&s_lock)
#define UNLOCK() ReleaseSRWLockExclusive(&s_lock)
#else
#include <pthread.h>
#include <unistd.h>
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
#define LOCK()   pthread_mutex_lock(&s_lock)
#define UNLOCK() pthread_mutex_unlock(&s_lock)
#endif
#ifdef __ANDROID__
#include <dlfcn.h>
#endif

#define TIMELINE_MAX 1200
#define SETTLE_FRAMES 12        /* after a change of size, before measuring again */

typedef struct { int height; unsigned frames, late; double seconds, gpu_ms, gpu_max; } level_total;
typedef struct { unsigned step; int height; float fps, gpu, gpu_max, worst, compile; unsigned late; } second;

static struct {
    int on, dynamic;
    unsigned last;                          /* length of the benchmark; 0 = none */
    unsigned clock; double clock_s;         /* the act's clock, and since when it says so */
    char report[1024];
    auto_control control;
    /* everything below, against the report thread: s_lock */
    auto_hist hist, gpu;
    level_total level[AUTO_LEVELS_MAX];
    int levels;
    second* line;
    unsigned lines, changes, drops, compiles, compiled_late, late;
    double measured_s, compile_ms, gpu_frame;
    double last_s, window_s, epoch_s;
    auto_window w;
    double w_gpu, w_gpu_max, w_worst, w_compile;
    unsigned w_gpu_n;
    int settle, timed, frame_compiled, complete;
    double cpu0, cpu_s, thread0, thread_s;
    double faults0, faults;
    int thermal_raw, thermal_worst;
    float headroom, headroom_worst;
} s = { .on = -1, .headroom = -1.0f, .headroom_worst = -1.0f };
static int s_height, s_finished, s_thermal, s_power_save, s_closing;

static int number(const char* name, int absent)
{
    const char* e = getenv(name);
    return e && *e ? atoi(e) : absent;
}

/* ---- this process ---- */
static double cpu_seconds(void)
{
#ifdef _WIN32
    FILETIME a, b, k, u;
    if (!GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u)) return 0.0;
    return (((double)k.dwHighDateTime + u.dwHighDateTime) * 4294967296.0 + k.dwLowDateTime + u.dwLowDateTime) * 1e-7;
#else
    struct timespec t;
    clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}
static double thread_seconds(void)
{
#ifdef _WIN32
    FILETIME a, b, k, u;
    if (!GetThreadTimes(GetCurrentThread(), &a, &b, &k, &u)) return 0.0;
    return (((double)k.dwHighDateTime + u.dwHighDateTime) * 4294967296.0 + k.dwLowDateTime + u.dwLowDateTime) * 1e-7;
#else
    struct timespec t;
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
#endif
}
/* Pages that had to come back from storage: the machine is short of memory. */
static double major_faults(void)
{
#ifdef _WIN32
    return 0.0;                 /* Windows counts these together with the cheap ones */
#else
    char t[1024], *p;
    double v = 0.0;
    FILE* f = fopen("/proc/self/stat", "r");
    if (!f) return 0.0;
    const size_t n = fread(t, 1, sizeof t - 1, f);
    fclose(f);
    t[n] = 0;
    if ((p = strrchr(t, ')')) != NULL) sscanf(p + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %lf", &v);
    return v;
#endif
}
static void memory_mb(double* used, double* available)
{
    *used = *available = -1.0;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS c;
    MEMORYSTATUSEX m = { .dwLength = sizeof m };
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c)) *used = (double)c.WorkingSetSize / 1048576.0;
    if (GlobalMemoryStatusEx(&m)) *available = (double)m.ullAvailPhys / 1048576.0;
#else
    char line[256];
    double v;
    FILE* f = fopen("/proc/self/status", "r");
    if (f) {
        while (fgets(line, sizeof line, f)) if (sscanf(line, "VmRSS: %lf", &v) == 1) *used = v / 1024.0;
        fclose(f);
    }
    if ((f = fopen("/proc/meminfo", "r")) != NULL) {
        while (fgets(line, sizeof line, f)) if (sscanf(line, "MemAvailable: %lf", &v) == 1) *available = v / 1024.0;
        fclose(f);
    }
#endif
}

/* ---- heat ---- */
void auto_gfx_set_thermal(int state) { __atomic_store_n(&s_thermal, state, __ATOMIC_RELAXED); }
void auto_gfx_set_power_save(int on) { __atomic_store_n(&s_power_save, on, __ATOMIC_RELAXED); }

static void read_thermal(void)
{
#ifdef __ANDROID__
    /* AThermal: Android 11 (status) and 12 (headroom), so looked up instead of linked. */
    static int tried;
    static void* manager;
    static int (*status)(void*);
    static float (*headroom)(void*, int);
    if (!tried) {
        tried = 1;
        void* lib = dlopen("libandroid.so", RTLD_NOW);
        void* (*acquire)(void) = lib ? (void* (*)(void))dlsym(lib, "AThermal_acquireManager") : NULL;
        if (acquire) {
            manager = acquire();
            status = (int (*)(void*))dlsym(lib, "AThermal_getCurrentThermalStatus");
            headroom = (float (*)(void*, int))dlsym(lib, "AThermal_getThermalHeadroom");
        }
        fprintf(stderr, "[auto] thermal status=%d headroom=%d\n", manager && status, manager && headroom);
    }
    if (!manager || !status) return;
    const int raw = status(manager);                    /* 0 none, 1 light, 2 moderate, 3 severe... */
    const float room = headroom ? headroom(manager, 10) : -1.0f;    /* 1.0 is where "severe" begins */
    LOCK();
    s.thermal_raw = raw;
    if (raw > s.thermal_worst) s.thermal_worst = raw;
    if (room == room && room >= 0.0f) {
        s.headroom = room;
        if (room > s.headroom_worst) s.headroom_worst = room;
    }
    UNLOCK();
    auto_gfx_set_thermal(raw >= 3 ? AUTO_THERMAL_HOT
                         : raw == 2 || (room == room && room > 0.95f) ? AUTO_THERMAL_WARM : AUTO_THERMAL_OK);
#endif
}

/* ---- report ---- */
static void write_report(void)
{
    char tmp[1100];
    double used, available;
    memory_mb(&used, &available);
    snprintf(tmp, sizeof tmp, "%s.tmp", s.report);
    FILE* f = fopen(tmp, "wb");
    if (!f) return;
    LOCK();
    const double frames = s.hist.n ? s.hist.n : 1, secs = s.measured_s > 0.0 ? s.measured_s : 1.0;
    const double gpu = s.timed && s.gpu.n ? s.gpu.sum / s.gpu.n : -1.0;
    const auto_evidence e = { s.late / frames, gpu < 0.0 ? -1.0 : gpu / AUTO_FRAME_MS,
                              s.late ? (double)s.compiled_late / s.late : 0.0, s.faults / secs,
                              auto_hist_percentile(&s.hist, 0.5), auto_hist_percentile(&s.hist, 0.95) };
    fprintf(f, "{\n \"version\": 1, \"complete\": %s, \"benchmark\": %s, \"dynamic\": %s,\n",
            s.complete ? "true" : "false", s.last ? "true" : "false", s.dynamic ? "true" : "false");
    fprintf(f, " \"height\": %d, \"seconds\": %.1f, \"frames\": %u, \"late\": %u, \"changes\": %u, \"drops\": %u,\n",
            s_height, s.measured_s, s.hist.n, s.late, s.changes, s.drops);
    fprintf(f, " \"fps\": %.2f, \"low1\": %.2f, \"low01\": %.2f, \"p50_ms\": %.2f, \"p95_ms\": %.2f, \"p99_ms\": %.2f, \"max_ms\": %.2f,\n",
            s.hist.n / secs, auto_hist_low_fps(&s.hist, 0.01), auto_hist_low_fps(&s.hist, 0.001),
            auto_hist_percentile(&s.hist, 0.5), auto_hist_percentile(&s.hist, 0.95), auto_hist_percentile(&s.hist, 0.99), s.hist.max);
    fprintf(f, " \"gpu_ms\": %.2f, \"gpu_p95_ms\": %.2f, \"cpu_ms\": %.2f, \"video_thread_ms\": %.2f,\n", gpu,
            gpu < 0.0 ? -1.0 : auto_hist_percentile(&s.gpu, 0.95), 1000.0 * s.cpu_s / frames, 1000.0 * s.thread_s / frames);
    fprintf(f, " \"compiles\": %u, \"compile_ms\": %.1f, \"compiled_late\": %u, \"major_faults\": %.0f, \"memory_mb\": %.0f, \"available_mb\": %.0f,\n",
            s.compiles, s.compile_ms, s.compiled_late, s.faults, used, available);
    fprintf(f, " \"thermal\": %d, \"thermal_worst\": %d, \"headroom\": %.2f, \"headroom_worst\": %.2f, \"power_save\": %s,\n",
            s.thermal_raw, s.thermal_worst, s.headroom, s.headroom_worst, s_power_save ? "true" : "false");
    fprintf(f, " \"bottleneck\": \"%s\",\n \"levels\": [", auto_bottleneck_name(auto_bottleneck(&e)));
    for (int i = 0, k = 0; i < s.levels; i++) {
        const level_total* l = &s.level[i];
        if (l->frames) fprintf(f, "%s\n  {\"height\": %d, \"seconds\": %.1f, \"frames\": %u, \"late\": %u, \"gpu_ms\": %.2f}", k++ ? "," : "",
                               l->height, l->seconds, l->frames, l->late, s.timed ? l->gpu_ms / l->frames : -1.0);
    }
    fprintf(f, "],\n \"timeline\": [");
    if (s.last)         /* step, height, fps, gpu, longest gpu, longest frame, late, compile ms */
        for (unsigned i = 0; i < s.lines; i++)
            fprintf(f, "%s\n  [%u, %d, %.1f, %.2f, %.2f, %.1f, %u, %.1f]", i ? "," : "", s.line[i].step, s.line[i].height,
                    s.line[i].fps, s.line[i].gpu, s.line[i].gpu_max, s.line[i].worst, s.line[i].late, s.line[i].compile);
    fprintf(f, "]\n}\n");
    UNLOCK();
    const int bad = ferror(f);
    if (fclose(f) || bad) { remove(tmp); return; }
#ifdef _WIN32
    MoveFileExA(tmp, s.report, MOVEFILE_REPLACE_EXISTING);
#else
    rename(tmp, s.report);
#endif
}

#ifdef _WIN32
static DWORD WINAPI watch(LPVOID unused)
#else
static void* watch(void* unused)
#endif
{
    (void)unused;
    for (unsigned tenth = 0;; tenth++) {
#ifdef _WIN32
        Sleep(100);
#else
        nanosleep(&(struct timespec){ 0, 100000000 }, NULL);
#endif
        const int closing = __atomic_load_n(&s_closing, __ATOMIC_ACQUIRE);
        if (tenth % 50u == 0u) read_thermal();
        if (s.report[0] && (closing || tenth % 50u == 49u)) write_report();
        if (closing) { __atomic_store_n(&s_finished, 1, __ATOMIC_RELEASE); return 0; }
    }
}

/* ---- renderer side ---- */
static int start(void)
{
    if (s.on >= 0) return s.on;
    const char* r = getenv("PS3RECOMP_AUTO_REPORT");
    const int height = number("PS3RECOMP_AUTO_RES_START", 0);
    s.dynamic = number("PS3RECOMP_AUTO_RES", 0) == 1;
    s.on = s.dynamic || height > 0 || (r && *r);
    if (!s.on) return 0;
    if (r) snprintf(s.report, sizeof s.report, "%s", r);
    s.last = auto_bench_frames();
    if (s.last) s.line = calloc(TIMELINE_MAX, sizeof *s.line);
    if (s.dynamic) {
        auto_control_init(&s.control, height > 0 ? height : 720, number("PS3RECOMP_AUTO_RES_MIN", 540),
                          number("PS3RECOMP_AUTO_RES_MAX", 1080), number("PS3RECOMP_AUTO_LOAD", 85) / 100.0);
        s_height = s.control.height[s.control.cur];
        s.levels = s.control.n;
        for (int i = 0; i < s.levels; i++) s.level[i].height = s.control.height[i];
    } else {
        s_height = height > 0 ? height : 0;
        s.levels = 1;
        s.level[0].height = s_height;
    }
    fprintf(stderr, "[auto] dynamic=%d height=%d benchmark=%u report=%s\n", s.dynamic, s_height, s.last,
            s.report[0] ? s.report : "none");
#ifdef _WIN32
    HANDLE thread = CreateThread(NULL, 0, watch, NULL, 0, NULL);
    if (thread) CloseHandle(thread);
#else
    pthread_t thread;
    if (pthread_create(&thread, NULL, watch, NULL) == 0) pthread_detach(thread);
#endif
    return 1;
}

int auto_gfx_height(void) { return start() ? s_height : 0; }
int auto_gfx_wants_gpu_time(void) { return start(); }
int auto_gfx_finished(void) { return s.on == 1 && __atomic_load_n(&s_finished, __ATOMIC_ACQUIRE); }

void auto_gfx_gpu_time(double ms)
{
    if (!start() || ms < 0.0) return;
    LOCK();
    s.timed = 1;
    s.gpu_frame += ms;
    UNLOCK();
}

void auto_gfx_compiled(double ms)
{
    if (!start()) return;
    LOCK();
    s.frame_compiled = 1;
    s.w_compile += ms;
    UNLOCK();
}

static void window_done(unsigned step, int measured)
{
    auto_window* w = &s.w;
    w->gpu_ms = s.timed && w->frames ? s.w_gpu / w->frames : -1.0;
    if (s.w_compile > 5.0) w->disturbed = 1;
    if (s.line && measured && s.lines < TIMELINE_MAX && s.window_s > 0.0)
        s.line[s.lines++] = (second){ step, s_height, (float)(w->frames / s.window_s), (float)w->gpu_ms, (float)s.w_gpu_max,
                                      (float)s.w_worst, (float)s.w_compile, (unsigned)w->late };
    if (s.dynamic && measured) {            /* menus say nothing about the act */
        const int heat = __atomic_load_n(&s_thermal, __ATOMIC_RELAXED);
        s.control.thermal = heat == AUTO_THERMAL_OK && __atomic_load_n(&s_power_save, __ATOMIC_RELAXED) ? AUTO_THERMAL_WARM : heat;
        const int h = auto_control_step(&s.control, w);
        if (h != s_height) {
            fprintf(stderr, "[auto] height %d -> %d late=%d/%d gpu_ms=%.2f thermal=%d\n", s_height, h, w->late, w->frames,
                    w->gpu_ms, s.control.thermal);
            s.changes++;
            if (h < s_height) s.drops++;
            s_height = h;
            s.settle = SETTLE_FRAMES;
        }
    }
    *w = (auto_window){ 0 };
    s.w_gpu = s.w_gpu_max = s.w_worst = s.w_compile = s.window_s = 0.0;
}

void auto_gfx_presented(double now, unsigned step)
{
    if (!start()) return;
    const double ms = (now - s.last_s) * 1000.0;
    const int fresh = s.last_s <= 0.0;
    const double cpu = cpu_seconds(), th = thread_seconds();
    LOCK();
    const double gpu = s.gpu_frame;
    s.gpu_frame = 0.0;
    s.last_s = now;
    if (!fresh && !s.complete) {
        if (s.last) {
            step = auto_bench_clock();
            if (step != s.clock || s.clock_s <= 0.0) { s.clock = step; s.clock_s = now; }
        }
        const int measured = !s.last || (step > 0 && step < s.last);
        const int loading = ms > 250.0;
        if (s.settle > 0) s.settle--;
        else if (loading) s.w.disturbed = 1;
        else {
            const int late = ms > AUTO_LATE_MS;
            s.w.frames++;
            s.w.late += late;
            s.w_gpu += gpu;
            s.window_s += ms * 0.001;
            if (gpu > s.w_gpu_max) s.w_gpu_max = gpu;
            if (ms > s.w_worst) s.w_worst = ms;
        }
        /* The totals keep every measured frame, also those around a change. */
        if (measured && (!loading || s.last)) {
            const int late = ms > AUTO_LATE_MS;
            auto_hist_add(&s.hist, ms);
            if (s.timed) auto_hist_add(&s.gpu, gpu);
            s.measured_s += ms * 0.001;
            s.late += late;
            if (s.frame_compiled) { s.compiles++; if (late) s.compiled_late++; }
            s.cpu_s += cpu - s.cpu0;
            s.thread_s += th - s.thread0;
            for (int i = 0; i < s.levels; i++)
                if (s.level[i].height == s_height) {
                    s.level[i].frames++; s.level[i].late += late; s.level[i].seconds += ms * 0.001; s.level[i].gpu_ms += gpu;
                }
        }
        if (s.window_s >= 1.0 || (s.w.disturbed && s.w.frames >= 30)) {
            const double f = major_faults();
            if (measured && s.faults0 > 0.0) s.faults += f - s.faults0;
            s.faults0 = f;
            if (measured) s.compile_ms += s.w_compile;
            window_done(step, measured);
        }
        /* An act that does not begin or stands still ends without a result. */
        const int stuck = s.last && now - s.clock_s > (step ? 20.0 : 240.0);
        if (s.last && (step >= s.last || stuck)) {
            s.complete = !stuck;
            __atomic_store_n(&s_closing, 1, __ATOMIC_RELEASE);
        }
    }
    s.frame_compiled = 0;
    s.cpu0 = cpu;
    s.thread0 = th;
    UNLOCK();
}
