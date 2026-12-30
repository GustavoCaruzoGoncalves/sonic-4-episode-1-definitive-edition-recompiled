/* perf_overlay.c -- see perf_overlay.h. */
#include "perf_overlay.h"
#include "perf_metrics.h"
#include "perf_panel.h"
#include "frame_clock.h"
#include "quick_menu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- the little platform code this file needs --------------------------- */
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
typedef WCHAR path_char;
static SRWLOCK s_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE s_wake = CONDITION_VARIABLE_INIT;
static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;
#define LOCK()    AcquireSRWLockExclusive(&s_lock)
#define TRYLOCK() TryAcquireSRWLockExclusive(&s_lock)
#define UNLOCK()  ReleaseSRWLockExclusive(&s_lock)
#define WAKE()    WakeConditionVariable(&s_wake)
#define WAIT(ms)  SleepConditionVariableSRW(&s_wake, &s_lock, (ms), 0)
static uint64_t now_ns(void)
{
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart / f.QuadPart) * 1000000000ull +
           (uint64_t)(c.QuadPart % f.QuadPart) * 1000000000ull / (uint64_t)f.QuadPart;
}
static FILE* open_path(const path_char* p, int write) { return _wfopen(p, write ? L"wb" : L"rb"); }
static uint64_t file_stamp(const path_char* p)
{
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(p, GetFileExInfoStandard, &d)) return 0;
    return (((uint64_t)d.ftLastWriteTime.dwHighDateTime << 32) | d.ftLastWriteTime.dwLowDateTime) ^ d.nFileSizeLow;
}
static int replace_file(const path_char* from, const path_char* to)
{
    return MoveFileExW(from, to, MOVEFILE_REPLACE_EXISTING) != 0;
}
#else
#include <pthread.h>
#include <sys/stat.h>
#include <time.h>
#ifdef __linux__
#include <sys/prctl.h>
#include <sys/resource.h>
#endif
typedef char path_char;
static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_wake = PTHREAD_COND_INITIALIZER;
static pthread_once_t s_once = PTHREAD_ONCE_INIT;
#define LOCK()    pthread_mutex_lock(&s_lock)
#define TRYLOCK() (pthread_mutex_trylock(&s_lock) == 0)
#define UNLOCK()  pthread_mutex_unlock(&s_lock)
#define WAKE()    pthread_cond_signal(&s_wake)
static void WAIT(unsigned ms)
{
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += (long)ms * 1000000L;
    t.tv_sec += t.tv_nsec / 1000000000L;
    t.tv_nsec %= 1000000000L;
    pthread_cond_timedwait(&s_wake, &s_lock, &t);
}
static uint64_t now_ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
}
static FILE* open_path(const path_char* p, int write) { return fopen(p, write ? "wb" : "rb"); }
static uint64_t file_stamp(const path_char* p)
{
    struct stat st;
    if (stat(p, &st) != 0) return 0;
    return ((uint64_t)st.st_mtim.tv_sec * 1000000000ull + (uint64_t)st.st_mtim.tv_nsec) ^
           ((uint64_t)st.st_size << 1) ^ ((uint64_t)st.st_ino << 32);
}
static int replace_file(const path_char* from, const path_char* to) { return rename(from, to) == 0; }
#endif

#define GET(v)    __atomic_load_n(&(v), __ATOMIC_ACQUIRE)
#define SET(v, x) __atomic_store_n(&(v), (x), __ATOMIC_RELEASE)

enum {
#ifdef __ANDROID__
    DRAW_MS = 200,            /* every picture costs a phone a redraw of its interface */
#else
    DRAW_MS = 100,            /* the graph moves ten times a second... */
#endif
    SAMPLE_MS = 500,          /* ...the numbers change twice, so they can be read */
    IDLE_MS = 500,            /* hidden: only looks at the settings file */
    RING = 512,               /* frame times kept; more than one drawing interval at 1000 FPS */
    WINDOWS = 120             /* half-second averages behind min/avg/max: the last minute */
};

/* ---- state ---------------------------------------------------------------
 * Presented frames go into rings with one writer (the thread that presents) and
 * one reader (the overlay's thread), joined by atomic counters. */
static uint32_t s_frame_us[RING];
static uint32_t s_frames;
static struct { uint32_t frames, us; } s_window[WINDOWS];
static uint32_t s_windows;
static uint64_t s_last_present;

static int s_visible, s_epoch, s_save, s_reread;
static int s_gpu_time_wanted;
static uint64_t s_gpu_time_us;

/* Under s_lock. */
static perf_settings s_set;
static struct { int w, h, rw, rh, left, right, top_left, top_right; float hz, battery; } s_out =
    { 0, 0, 0, 0, 0, 0, 0, 0, 0.0f, PERF_NA };
static float (*s_vram)(void);
static struct { uint8_t* px; size_t cap; perf_picture pic; int out_w, out_h, epoch; } s_front;
static int s_redraw;

/* The overlay's thread only. */
static path_char s_path[1024], s_temp[1032];
static uint64_t s_stamp;
static float s_density;

static void read_settings(void)
{
    char text[4096];
    size_t n = 0;
    perf_settings next;
    FILE* f = s_path[0] ? open_path(s_path, 0) : NULL;
    s_stamp = s_path[0] ? file_stamp(s_path) : 0;
    if (f) { n = fread(text, 1, sizeof text - 1, f); fclose(f); }
    text[n] = 0;
    perf_settings_parse(&next, text);
    if (!f) {
        const char* e = getenv("PS3RECOMP_OVERLAY");
        next.enabled = !s_path[0] && e && e[0] == '1';
    }
    LOCK();
    s_set = next;
    s_redraw = 1;
    if (!GET(s_save) && next.enabled != GET(s_visible)) {
        __atomic_add_fetch(&s_epoch, 1, __ATOMIC_ACQ_REL);
        SET(s_visible, next.enabled);
    }
    UNLOCK();
}

/* Changes only the "enabled" line: the rest belongs to the launcher. */
static void save_visible(void)
{
    char text[4096], out[4200];
    size_t n = 0, o;
    const char* p = text;
    FILE* f;
    SET(s_save, 0);
    if (!s_path[0]) return;
    if ((f = open_path(s_path, 0)) != NULL) { n = fread(text, 1, sizeof text - 1, f); fclose(f); }
    text[n] = 0;
    o = (size_t)snprintf(out, sizeof out, "enabled = %d\n", GET(s_visible) ? 1 : 0);
    while (*p) {
        const char* e = strchr(p, '\n');
        const size_t len = e ? (size_t)(e - p) + 1u : strlen(p);
        if (strncmp(p, "enabled", 7) != 0 && o + len < sizeof out) { memcpy(out + o, p, len); o += len; }
        p += len;
    }
    if (!(f = open_path(s_temp, 1))) return;
    n = fwrite(out, 1, o, f);
    if (fclose(f) == 0 && n == o && replace_file(s_temp, s_path)) s_stamp = file_stamp(s_path);
}

static void frame_statistics(perf_values* v)
{
    const uint32_t frames = GET(s_frames), windows = GET(s_windows);
    uint32_t i, n = windows < WINDOWS - 1u ? windows : WINDOWS - 1u, count = 0, us = 0;
    double sum_frames = 0.0, sum_us = 0.0;
    v->fps_min = v->fps_max = v->fps_avg = v->fps = v->frame_ms = PERF_PENDING;
    for (i = 0; i < n; i++) {
        const uint32_t k = (windows - 1u - i) % WINDOWS;
        const float fps = s_window[k].us ? (float)(s_window[k].frames * 1e6 / s_window[k].us) : 0.0f;
        if (!i || fps < v->fps_min) v->fps_min = fps;
        if (!i || fps > v->fps_max) v->fps_max = fps;
        sum_frames += s_window[k].frames;
        sum_us += s_window[k].us;
    }
    if (sum_us > 0.0) v->fps_avg = (float)(sum_frames * 1e6 / sum_us);
    /* Current: the frames of the last half second. */
    for (i = 0; i < frames && i < RING - 1u && us < SAMPLE_MS * 1000u; i++, count++) us += s_frame_us[(frames - 1u - i) % RING];
    if (us) { v->fps = (float)(count * 1e6 / us); v->frame_ms = (float)us / 1000.0f / (float)count; }
}

static void frame_graph_copy(perf_values* v)
{
    const uint32_t frames = GET(s_frames);
    const int n = frames < PERF_GRAPH_FRAMES ? (int)frames : PERF_GRAPH_FRAMES;
    int i;
    for (i = 0; i < n; i++) v->graph[i] = (float)s_frame_us[(frames - (uint32_t)(n - i)) % RING] / 1000.0f;
    v->graph_count = n;
}

static void overlay_thread(void)
{
    static perf_values v;
    static uint8_t* back;
    size_t back_cap = 0;
    uint64_t sampled = 0, checked = 0;
    int shown = 0;
    perf_metrics met = { PERF_PENDING, PERF_PENDING, PERF_PENDING, PERF_PENDING, PERF_PENDING };
    const char* density = getenv("PS3RECOMP_DISPLAY_DENSITY");
    s_density = density ? (float)atof(density) : 0.0f;
    for (;;) {
        perf_settings set;
        float (*vram)(void);
        uint64_t now;
        int w, h, ow, oh, x, y, margin, max_w, epoch;
        float px;

        LOCK();
        if (!s_redraw && !GET(s_save)) WAIT(GET(s_visible) ? DRAW_MS : IDLE_MS);
        s_redraw = 0;
        UNLOCK();

        if (GET(s_save)) save_visible();
        now = now_ns();
        if (s_path[0] && (GET(s_reread) || now - checked >= IDLE_MS * 1000000ull)) {
            const int told = __atomic_exchange_n(&s_reread, 0, __ATOMIC_ACQ_REL);
            checked = now;
            if (told || file_stamp(s_path) != s_stamp) read_settings();
        }
        /* Nothing is being shown while the game is hidden or paused by the system. */
        if (!GET(s_visible) || (int64_t)(now - GET(s_last_present)) > 1000000000ll) {
            SET(s_gpu_time_wanted, 0);
            shown = 0;
            continue;
        }
        epoch = GET(s_epoch);
        if (!shown) {
            shown = 1;
            sampled = 0;
            perf_metrics_restart();
        }

        LOCK();
        set = s_set;
        vram = s_vram;
        ow = s_out.w; oh = s_out.h;
        v.output_w = ow; v.output_h = oh;
        v.render_w = s_out.rw; v.render_h = s_out.rh;
        v.refresh_hz = s_out.hz > 0.0f ? s_out.hz : PERF_NA;
        v.battery_c = s_out.battery;
        UNLOCK();
        if (ow <= 0 || oh <= 0) continue;

        if (!sampled || now - sampled >= SAMPLE_MS * 1000000ull) {
            const uint64_t gpu_us = __atomic_exchange_n(&s_gpu_time_us, 0, __ATOMIC_ACQ_REL);
            const int timed = GET(s_gpu_time_wanted);
            float goal;
            perf_metrics_sample(&met);
            v.cpu = met.cpu; v.gpu = met.gpu; v.cpu_c = met.cpu_c; v.gpu_c = met.gpu_c; v.ram_mb = met.ram_mb;
            if (met.gpu == PERF_NA) {
                if (timed == 1 && sampled) {
                    /* No work at all in half a second means the renderer has no timer. */
                    const float load = (float)((double)gpu_us * 1e5 / (double)(now - sampled));
                    v.gpu = gpu_us ? (load > 100.0f ? 100.0f : load) : PERF_NA;
                } else v.gpu = timed == 1 ? PERF_NA : PERF_PENDING;
                SET(s_gpu_time_wanted, 1);
            }
            v.vram_mb = vram ? vram() : PERF_NA;
            v.fps_limit = (int)frame_clock_present_fps();
            goal = v.fps_limit > 0 ? (float)v.fps_limit : 60.0f;
            if (v.refresh_hz > 0.0f && goal > v.refresh_hz) goal = v.refresh_hz;
            v.target_ms = 1000.0f / goal;
            frame_statistics(&v);
            sampled = now;
        }
        frame_graph_copy(&v);

        margin = (ow < oh ? ow : oh) / 60;
        LOCK();
        x = s_out.left + (set.corner == PERF_TOP_LEFT ? s_out.top_left : 0);
        w = s_out.right + (set.corner == PERF_TOP_RIGHT ? s_out.top_right : 0);
        UNLOCK();
        max_w = ow - x - w - 2 * margin;
        if (max_w < ow / 3) { x = w = 0; max_w = ow - 2 * margin; }
        {
            const int inset_l = x, inset_r = w;
            px = perf_panel_text_px(&set, ow, oh, s_density);
            perf_panel_measure(&set, &v, px, max_w, &w, &h);
            if (w > ow) w = ow;
            if (h > oh) h = oh;
            x = set.corner == PERF_TOP_LEFT || set.corner == PERF_BOTTOM_LEFT
                ? inset_l + margin : ow - inset_r - margin - w;
            y = set.corner == PERF_TOP_LEFT || set.corner == PERF_TOP_RIGHT ? margin : oh - margin - h;
            if (x < 0) x = 0;
            if (y < 0) y = 0;
            if (x + w > ow) x = ow - w;
            if (y + h > oh) y = oh - h;
        }
        if (w > 0 && h > 0) {
            const size_t need = (size_t)w * (size_t)h * 4u;
            if (need > back_cap) {
                uint8_t* bigger = (uint8_t*)realloc(back, need);
                if (!bigger) continue;
                back = bigger;
                back_cap = need;
            }
            perf_panel_draw(&set, &v, px, max_w, back, w, h);
        }
        LOCK();
        {
            uint8_t* px_old = s_front.px;
            const size_t cap_old = s_front.cap;
            s_front.px = back; s_front.cap = back_cap;
            back = px_old; back_cap = cap_old;
            s_front.pic.rgba = s_front.px;
            s_front.pic.x = x; s_front.pic.y = y; s_front.pic.w = w; s_front.pic.h = h;
            s_front.pic.version++;
            s_front.out_w = ow; s_front.out_h = oh; s_front.epoch = epoch;
        }
        UNLOCK();
    }
}

#ifdef _WIN32
static DWORD WINAPI thread_main(void* arg)
{
    (void)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    overlay_thread();
    return 0;
}
static BOOL CALLBACK start_once(INIT_ONCE* once, void* arg, void** out)
{
    HANDLE t;
    (void)once; (void)arg; (void)out;
    if (GetEnvironmentVariableW(L"PS3RECOMP_OVERLAY_CONFIG", s_path, 1024) >= 1024) s_path[0] = 0;
    if (s_path[0]) { lstrcpyW(s_temp, s_path); lstrcatW(s_temp, L".tmp"); }
    read_settings();
    t = CreateThread(NULL, 256 * 1024, thread_main, NULL, 0, NULL);
    if (t) CloseHandle(t);
    return TRUE;
}
void perf_overlay_start(void) { InitOnceExecuteOnce(&s_once, start_once, NULL, NULL); }
#else
static void* thread_main(void* arg)
{
    (void)arg;
#ifdef __linux__
    prctl(PR_SET_NAME, "perf-overlay", 0, 0, 0);
    setpriority(PRIO_PROCESS, 0, 10);      /* on Linux: this thread only */
#endif
    overlay_thread();
    return NULL;
}
static void start_once(void)
{
    const char* p = getenv("PS3RECOMP_OVERLAY_CONFIG");
    pthread_t t;
    if (p && p[0] && strlen(p) < sizeof s_path) {
        strcpy(s_path, p);
        snprintf(s_temp, sizeof s_temp, "%s.tmp", p);
    }
    read_settings();
    if (pthread_create(&t, NULL, thread_main, NULL) == 0) pthread_detach(t);
}
void perf_overlay_start(void) { pthread_once(&s_once, start_once); }
#endif

/* ---- called by the runtimes --------------------------------------------- */

/* The quick menu takes the place of the panel while it is open. The thread that draws only. */
static int s_menu_given;

int perf_overlay_enabled(void) { return GET(s_visible); }
int perf_overlay_top_right(void)
{
    static int known;
    if (!GET(s_visible)) return 0;
    if (TRYLOCK()) {
        const perf_picture* p = &s_front.pic;
        const int there = p->w > 0 && p->x + p->w > s_front.out_w * 2 / 3 && p->y < s_front.out_h / 8;
        SET(known, there ? p->y + p->h : 0);
        UNLOCK();
    }
    return GET(known);
}
int perf_overlay_visible(void) { return GET(s_visible) || quick_menu_is_open(); }

int perf_overlay_toggle(void)
{
    int on;
    perf_overlay_start();
    LOCK();
    on = !GET(s_visible);
    __atomic_add_fetch(&s_epoch, 1, __ATOMIC_ACQ_REL);   /* an old picture must not flash up */
    SET(s_save, 1);
    SET(s_visible, on);
    s_redraw = 1;
    WAKE();
    UNLOCK();
    return on;
}

void perf_overlay_settings_changed(void)
{
    perf_overlay_start();
    LOCK();
    SET(s_reread, 1);
    s_redraw = 1;
    WAKE();
    UNLOCK();
}

int perf_overlay_key(int key, int mods)
{
    int hit;
    perf_overlay_start();
    LOCK();
    hit = key != PERF_KEY_NONE && key == s_set.key && mods == s_set.mods;
    UNLOCK();
    if (hit) perf_overlay_toggle();
    return hit;
}

int perf_overlay_gesture(void)
{
    int on;
    perf_overlay_start();
    LOCK();
    on = s_set.gesture;
    UNLOCK();
    return on;
}

void perf_overlay_presented(void)
{
    static uint32_t frames, us;             /* the half second being filled */
    const uint64_t now = now_ns(), last = GET(s_last_present), dt = (now - last) / 1000u;
    const uint32_t f = s_frames, k = s_windows;
    if (!last) perf_overlay_start();
    SET(s_last_present, now);
    if (!last || dt > 1000000u) {           /* start, loading or a pause: not a frame time */
        frames = us = 0;
        return;
    }
    s_frame_us[f % RING] = (uint32_t)dt;
    SET(s_frames, f + 1u);
    frames++;
    us += (uint32_t)dt;
    if (us < 500000u) return;
    s_window[k % WINDOWS].frames = frames;
    s_window[k % WINDOWS].us = us;
    SET(s_windows, k + 1u);
    frames = us = 0;
}

void perf_overlay_set_output(int width, int height, int render_width, int render_height, float hz)
{
    perf_overlay_start();
    LOCK();
    s_out.w = width; s_out.h = height; s_out.rw = render_width; s_out.rh = render_height;
    s_out.hz = hz;
    s_redraw = 1;
    WAKE();
    UNLOCK();
}

void perf_overlay_set_gpu(uint32_t vendor, uint32_t device) { perf_metrics_set_gpu(vendor, device); }

void perf_overlay_set_vram_source(float (*megabytes)(void))
{
    LOCK();
    s_vram = megabytes;
    UNLOCK();
}

int perf_overlay_wants_gpu_time(void) { return GET(s_gpu_time_wanted); }

void perf_overlay_add_gpu_time(double milliseconds)
{
    if (milliseconds > 0.0) __atomic_add_fetch(&s_gpu_time_us, (uint64_t)(milliseconds * 1000.0), __ATOMIC_RELAXED);
}

void perf_overlay_set_insets(int left, int right, int top_left, int top_right)
{
    LOCK();
    s_out.left = left; s_out.right = right; s_out.top_left = top_left; s_out.top_right = top_right;
    s_redraw = 1;
    WAKE();
    UNLOCK();
}

void perf_overlay_set_battery(float celsius)
{
    LOCK();
    s_out.battery = celsius;
    UNLOCK();
}

int perf_overlay_acquire(int width, int height, perf_picture* p)
{
    quick_menu_picture menu;
    if (width && quick_menu_draw(width, height, &menu)) {
        const perf_picture as = { menu.rgba, menu.x, menu.y, menu.w, menu.h, menu.version, width, height };
        *p = as;
        s_menu_given = 1;
        return 1;
    }
    if (!GET(s_visible) || !TRYLOCK()) return 0;
    if ((width && (s_front.out_w != width || s_front.out_h != height)) || s_front.epoch != GET(s_epoch) || s_front.pic.w <= 0) {
        UNLOCK();
        return 0;
    }
    *p = s_front.pic;
    p->out_w = s_front.out_w;
    p->out_h = s_front.out_h;
    return 1;
}

void perf_overlay_release(void)
{
    if (s_menu_given) s_menu_given = 0;
    else UNLOCK();
}
