#include "perf_overlay.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef __ANDROID__
#include <unistd.h>
#endif
#ifdef _WIN32
#include <psapi.h>
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

enum { kFrames = 600 };

static struct {
    int enabled;
    int inited;
    double dt[kFrames];
    int head;
    int count;
    unsigned flips_at[kFrames];
    char gpu[80];
    unsigned api;
    int swap_w, swap_h, game_w, game_h, present_mode;
    double last_sample;
    double last_raster;
    int proc_pct;          /* percent of one core; -1 unknown */
    int rss_kb;            /* -1 unknown */
    int cpu_mhz;           /* -1 unknown */
    int gpu_mhz;           /* -1 unknown */
    int cpu_c;             /* tenths of a degree, -1 unknown */
    int gpu_c;
    int throttle;          /* -1 unknown, 0 none, 1 yes */
    char top_core[32];
} g;

extern unsigned cellGcm_flip_request_count(void);

static double now_sec(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)f.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static void ensure_init(void)
{
    const char* e;
    if (g.inited) return;
    g.inited = 1;
    g.proc_pct = g.rss_kb = g.cpu_mhz = g.gpu_mhz = g.cpu_c = g.gpu_c = g.throttle = -1;
    snprintf(g.top_core, sizeof g.top_core, "N/A");
    e = getenv("PS3RECOMP_OVERLAY");
    g.enabled = (e && e[0] && e[0] != '0') ? 1 : 0;
}

void perf_overlay_set_enabled(int on) { ensure_init(); g.enabled = on ? 1 : 0; }
/* The toggle is a diagnostic: it only works with PS3RECOMP_OVERLAY_HOTKEY=1
 * (or when PS3RECOMP_OVERLAY already turned the overlay on). */
void perf_overlay_toggle(void)
{
    const char* e = getenv("PS3RECOMP_OVERLAY_HOTKEY");
    const char* o = getenv("PS3RECOMP_OVERLAY");
    ensure_init();
    if (!(e && e[0] && e[0] != '0') && !(o && o[0] && o[0] != '0')) return;
    g.enabled = !g.enabled;
}
int perf_overlay_enabled(void) { ensure_init(); return g.enabled; }

int perf_overlay_draw_in_frame(void)
{
    const char* e;
    if (!perf_overlay_enabled()) return 0;
#ifdef __ANDROID__
    e = getenv("PS3RECOMP_OVERLAY_IN_FRAME");
    return (e && e[0] && e[0] != '0') ? 1 : 0;
#else
    return 1;
#endif
}

void perf_overlay_set_gpu(const char* name, unsigned api_version)
{
    ensure_init();
    if (name && name[0]) snprintf(g.gpu, sizeof g.gpu, "%s", name);
    g.api = api_version;
}

void perf_overlay_set_present(int swap_w, int swap_h, int game_w, int game_h, int present_mode)
{
    ensure_init();
    g.swap_w = swap_w; g.swap_h = swap_h;
    g.game_w = game_w; g.game_h = game_h;
    g.present_mode = present_mode;
}

void perf_overlay_note_frame(double dt_sec)
{
    unsigned flip;
    ensure_init();
    if (!g.enabled) return;
    if (dt_sec < 0.0 || dt_sec > 5.0) dt_sec = 0.0;
    g.dt[g.head] = dt_sec;
    flip = cellGcm_flip_request_count();
    g.flips_at[g.head] = flip;
    g.head = (g.head + 1) % kFrames;
    if (g.count < kFrames) g.count++;
}

static int cmp_double(const void* a, const void* b)
{
    const double d = *(const double*)a - *(const double*)b;
    return d < 0.0 ? -1 : d > 0.0 ? 1 : 0;
}

#ifdef __ANDROID__
static int read_file(const char* path, char* buf, int cap)
{
    FILE* f = fopen(path, "r");
    int n;
    if (!f) return -1;
    n = (int)fread(buf, 1, (size_t)(cap - 1), f);
    fclose(f);
    if (n < 0) return -1;
    buf[n] = 0;
    return n;
}

static void sample_android(void)
{
    static unsigned long long prev_proc, prev_total;
    static double prev_wall;
    static int have;
    char buf[4096];
    unsigned long long ut = 0, st = 0, total = 0, idle = 0;
    int mhz = -1, best = -1, bi = -1;
    struct timespec ts;
    double wall = 0.0;
    FILE* f;
    g.proc_pct = g.rss_kb = g.cpu_mhz = g.gpu_mhz = g.cpu_c = g.gpu_c = -1;
    g.throttle = -1;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0)
        wall = (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
    f = fopen("/proc/self/stat", "r");
    if (f) {
        char line[512];
        char* rp;
        /* comm can contain spaces, so fields start after the last ')'. */
        if (fgets(line, sizeof line, f) && (rp = strrchr(line, ')')) &&
            sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) == 2) {
            unsigned long long proc = ut + st;
            FILE* c = fopen("/proc/stat", "r");
            if (c && fgets(buf, sizeof buf, c)) {
                unsigned long long user, nice, sys, idl, iow, irq, sirq;
                if (sscanf(buf, "cpu %llu %llu %llu %llu %llu %llu %llu",
                           &user, &nice, &sys, &idl, &iow, &irq, &sirq) == 7) {
                    total = user + nice + sys + idl + iow + irq + sirq;
                    idle = idl + iow;
                }
            }
            if (c) fclose(c);
            if (have && total > prev_total) {
                unsigned long long dp = proc - prev_proc;
                unsigned long long dt = total - prev_total;
                long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
                if (ncpu < 1) ncpu = 1;
                g.proc_pct = (int)((dp * 100ull * (unsigned long long)ncpu) / dt);
            } else if (have && wall > prev_wall) {
                /* /proc/stat is blocked for apps on this device. Compare the
                 * process tick delta with elapsed monotonic time instead. */
                long ticks = sysconf(_SC_CLK_TCK);
                double span = wall - prev_wall;
                if (ticks < 1) ticks = 100;
                if (span > 0.05)
                    g.proc_pct = (int)((double)(proc - prev_proc) * 100.0 / (span * (double)ticks));
            }
            prev_proc = proc;
            prev_total = total;
            prev_wall = wall;
            have = 1;
            (void)idle;
        }
        fclose(f);
    }
    if (read_file("/proc/self/status", buf, sizeof buf) > 0) {
        char* p = strstr(buf, "VmRSS:");
        if (p) g.rss_kb = atoi(p + 6);
    }
    f = fopen("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "r");
    if (f) { if (fscanf(f, "%d", &mhz) == 1) g.cpu_mhz = mhz / 1000; fclose(f); }
    f = fopen("/sys/class/kgsl/kgsl-3d0/gpuclk", "r");
    if (!f) f = fopen("/sys/class/kgsl/kgsl-3d0/devfreq/cur_freq", "r");
    if (f) {
        long hz = 0;
        if (fscanf(f, "%ld", &hz) == 1) g.gpu_mhz = (int)(hz / 1000000L);
        fclose(f);
    }
    /* Thermal zones are optional and often unreadable to an app. */
    for (int i = 0; i < 40; i++) {
        char path[96], type[64];
        int temp = 0;
        snprintf(path, sizeof path, "/sys/class/thermal/thermal_zone%d/type", i);
        if (read_file(path, type, sizeof type) < 0) break;
        snprintf(path, sizeof path, "/sys/class/thermal/thermal_zone%d/temp", i);
        f = fopen(path, "r");
        if (!f || fscanf(f, "%d", &temp) != 1) { if (f) fclose(f); continue; }
        fclose(f);
        if (temp > 1000) temp /= 1000;
        if (strstr(type, "cpu") || strstr(type, "CPU")) {
            if (temp > best) { best = temp; bi = i; }
        } else if ((strstr(type, "gpu") || strstr(type, "GPU")) && g.gpu_c < 0) {
            g.gpu_c = temp * 10;
        }
    }
    if (best >= 0) {
        g.cpu_c = best * 10;
        snprintf(g.top_core, sizeof g.top_core, "cpu-zone%d %dC", bi, best);
    }
}
#endif

#ifdef _WIN32
static void sample_windows(void)
{
    static ULONGLONG prev_proc, prev_stamp;
    static int have;
    FILETIME create, exit, kernel, user, now;
    ULARGE_INTEGER k, u;
    MEMORYSTATUSEX mem;
    g.proc_pct = g.rss_kb = g.cpu_mhz = g.gpu_mhz = g.cpu_c = g.gpu_c = -1;
    g.throttle = -1;
    snprintf(g.top_core, sizeof g.top_core, "N/A");
    if (GetProcessTimes(GetCurrentProcess(), &create, &exit, &kernel, &user)) {
        k.LowPart = kernel.dwLowDateTime; k.HighPart = kernel.dwHighDateTime;
        u.LowPart = user.dwLowDateTime; u.HighPart = user.dwHighDateTime;
        GetSystemTimeAsFileTime(&now);
        if (have) {
            ULONGLONG dp = (k.QuadPart + u.QuadPart) - prev_proc;
            ULONGLONG dw;
            ULARGE_INTEGER stamp;
            stamp.LowPart = now.dwLowDateTime; stamp.HighPart = now.dwHighDateTime;
            dw = stamp.QuadPart - prev_stamp;
            if (dw > 0) {
                SYSTEM_INFO si;
                GetSystemInfo(&si);
                g.proc_pct = (int)((dp * 100ull) / dw);
                (void)si;
            }
        }
        {
            ULARGE_INTEGER stamp;
            stamp.LowPart = now.dwLowDateTime; stamp.HighPart = now.dwHighDateTime;
            prev_proc = k.QuadPart + u.QuadPart;
            prev_stamp = stamp.QuadPart;
            have = 1;
        }
    }
    memset(&mem, 0, sizeof mem);
    mem.dwLength = sizeof mem;
    if (GlobalMemoryStatusEx(&mem))
        g.rss_kb = (int)(mem.ullAvailPhys / 1024ull); /* replaced below with process working set */
    {
        PROCESS_MEMORY_COUNTERS pmc;
        memset(&pmc, 0, sizeof pmc);
        pmc.cb = sizeof pmc;
        if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc))
            g.rss_kb = (int)(pmc.WorkingSetSize / 1024ull);
    }
}
#endif

static void sample_system(void)
{
    double t = now_sec();
    if (g.last_sample != 0.0 && t - g.last_sample < 0.5) return;
    g.last_sample = t;
#ifdef __ANDROID__
    sample_android();
#elif defined(_WIN32)
    sample_windows();
#else
    g.proc_pct = g.rss_kb = g.cpu_mhz = g.gpu_mhz = g.cpu_c = g.gpu_c = g.throttle = -1;
#endif
}

static const char* present_name(int mode)
{
    switch (mode) {
    case 0: return "immediate";
    case 1: return "mailbox";
    case 2: return "fifo";
    case 3: return "fifo-relaxed";
    default: return "N/A";
    }
}

static void fmt_opt_int(char* dst, int cap, int v, const char* suffix)
{
    if (v < 0) snprintf(dst, (size_t)cap, "N/A");
    else snprintf(dst, (size_t)cap, "%d%s", v, suffix ? suffix : "");
}

int perf_overlay_text(char* out, int cap)
{
    double copy[kFrames];
    int n, i, over16 = 0, over33 = 0;
    double sum = 0.0, last, p50, p95, p99, fps, avg, min_fps, guest = 0.0;
    unsigned f0, f1;
    char proc[24], rss[24], mhz[24], gmhz[24], tc[24], tg[24];
    if (!out || cap < 16) return 0;
    ensure_init();
    if (g.enabled) sample_system();
    n = g.count;
    if (n <= 0) {
        snprintf(out, (size_t)cap, "FPS N/A\nwaiting for presents");
        return (int)strlen(out);
    }
    for (i = 0; i < n; i++) {
        int idx = (g.head - n + i + kFrames) % kFrames;
        copy[i] = g.dt[idx];
        sum += copy[i];
        if (copy[i] * 1000.0 > 16.67) over16++;
        if (copy[i] * 1000.0 > 33.33) over33++;
    }
    last = copy[n - 1];
    qsort(copy, (size_t)n, sizeof copy[0], cmp_double);
    p50 = copy[n / 2] * 1000.0;
    p95 = copy[(n * 95) / 100] * 1000.0;
    p99 = copy[(n * 99) / 100] * 1000.0;
    fps = last > 0.0001 ? 1.0 / last : 0.0;
    avg = sum > 0.0 ? (double)n / sum : 0.0;
    min_fps = copy[n - 1] > 0.0001 ? 1.0 / copy[n - 1] : 0.0;
    f0 = g.flips_at[(g.head - n + kFrames) % kFrames];
    f1 = g.flips_at[(g.head - 1 + kFrames) % kFrames];
    if (sum > 0.0 && f1 >= f0) guest = (double)(f1 - f0) / sum;
    fmt_opt_int(proc, 24, g.proc_pct, "%");
    fmt_opt_int(rss, 24, g.rss_kb < 0 ? -1 : g.rss_kb / 1024, " MB");
    fmt_opt_int(mhz, 24, g.cpu_mhz, " MHz");
    fmt_opt_int(gmhz, 24, g.gpu_mhz, " MHz");
    if (g.cpu_c < 0) snprintf(tc, sizeof tc, "N/A");
    else snprintf(tc, sizeof tc, "%d.%dC", g.cpu_c / 10, g.cpu_c % 10);
    if (g.gpu_c < 0) snprintf(tg, sizeof tg, "N/A");
    else snprintf(tg, sizeof tg, "%d.%dC", g.gpu_c / 10, g.gpu_c % 10);
    snprintf(out, (size_t)cap,
             "FPS %.1f  avg %.1f  min %.1f | frame %.2f ms | CPU %s | GPU N/A\n"
             "p50 %.1f  p95 %.1f  p99 %.1f  >16.7ms %d  >33.3ms %d  guest %.1f\n"
             "rss %s   cpu %s  %s   gpu %s  %s\n"
             "gpu util N/A   throttle %s\n"
             "%s  Vulkan %u.%u.%u\n"
             "swap %dx%d %s   game %dx%d",
             fps, avg, min_fps, last * 1000.0, proc,
             p50, p95, p99, over16, over33, guest,
             rss, mhz, g.top_core, gmhz, tg,
             g.throttle < 0 ? "N/A" : (g.throttle ? "yes" : "no"),
             g.gpu[0] ? g.gpu : "N/A",
             (g.api >> 22) & 0x3ffu, (g.api >> 12) & 0x3ffu, g.api & 0xfffu,
             g.swap_w, g.swap_h, present_name(g.present_mode), g.game_w, g.game_h);
    return (int)strlen(out);
}

int perf_overlay_graph(int* ms_x100, int n)
{
    int have, i, take;
    if (!ms_x100 || n <= 0) return 0;
    have = g.count;
    take = have < n ? have : n;
    for (i = 0; i < take; i++) {
        int idx = (g.head - take + i + kFrames) % kFrames;
        int v = (int)(g.dt[idx] * 100000.0);
        if (v < 0) v = 0;
        if (v > 10000) v = 10000;
        ms_x100[i] = v;
    }
    return take;
}

/* 8x8 glyphs, bit 7 is the left pixel. Space, digits, A-Z and a few marks. */
static const unsigned char* glyph(char c)
{
    static const unsigned char g0[]  = {0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0x00};
    static const unsigned char g1[]  = {0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0x00};
    static const unsigned char g2[]  = {0x3C,0x66,0x06,0x0C,0x18,0x30,0x7E,0x00};
    static const unsigned char g3[]  = {0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0x00};
    static const unsigned char g4[]  = {0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0x00};
    static const unsigned char g5[]  = {0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0x00};
    static const unsigned char g6[]  = {0x1C,0x30,0x60,0x7C,0x66,0x66,0x3C,0x00};
    static const unsigned char g7[]  = {0x7E,0x06,0x0C,0x18,0x30,0x30,0x30,0x00};
    static const unsigned char g8[]  = {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0x00};
    static const unsigned char g9[]  = {0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0x00};
    static const unsigned char gA[]  = {0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0x00};
    static const unsigned char gB[]  = {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0x00};
    static const unsigned char gC[]  = {0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0x00};
    static const unsigned char gD[]  = {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0x00};
    static const unsigned char gE[]  = {0x7E,0x60,0x60,0x7C,0x60,0x60,0x7E,0x00};
    static const unsigned char gF[]  = {0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0x00};
    static const unsigned char gG[]  = {0x3C,0x66,0x60,0x6E,0x66,0x66,0x3C,0x00};
    static const unsigned char gH[]  = {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0x00};
    static const unsigned char gI[]  = {0x3C,0x18,0x18,0x18,0x18,0x18,0x3C,0x00};
    static const unsigned char gJ[]  = {0x1E,0x0C,0x0C,0x0C,0x0C,0x6C,0x38,0x00};
    static const unsigned char gK[]  = {0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0x00};
    static const unsigned char gL[]  = {0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0x00};
    static const unsigned char gM[]  = {0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0x00};
    static const unsigned char gN[]  = {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0x00};
    static const unsigned char gO[]  = {0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0x00};
    static const unsigned char gP[]  = {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0x00};
    static const unsigned char gQ[]  = {0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0x00};
    static const unsigned char gR[]  = {0x7C,0x66,0x66,0x7C,0x6C,0x66,0x66,0x00};
    static const unsigned char gS[]  = {0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0x00};
    static const unsigned char gT[]  = {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0x00};
    static const unsigned char gU[]  = {0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0x00};
    static const unsigned char gV[]  = {0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0x00};
    static const unsigned char gW[]  = {0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0x00};
    static const unsigned char gX[]  = {0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0x00};
    static const unsigned char gY[]  = {0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0x00};
    static const unsigned char gZ[]  = {0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0x00};
    static const unsigned char sp[]  = {0,0,0,0,0,0,0,0};
    static const unsigned char dot[] = {0x00,0x00,0x00,0x00,0x00,0x18,0x18,0x00};
    static const unsigned char pct[] = {0x62,0x64,0x08,0x10,0x20,0x4C,0x8C,0x00};
    static const unsigned char col[] = {0x00,0x18,0x18,0x00,0x18,0x18,0x00,0x00};
    static const unsigned char sla[] = {0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x00};
    static const unsigned char dsh[] = {0x00,0x00,0x00,0x7E,0x00,0x00,0x00,0x00};
    static const unsigned char gt[]  = {0x60,0x30,0x18,0x0C,0x18,0x30,0x60,0x00};
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    switch (c) {
    case '0': return g0; case '1': return g1; case '2': return g2; case '3': return g3;
    case '4': return g4; case '5': return g5; case '6': return g6; case '7': return g7;
    case '8': return g8; case '9': return g9;
    case 'A': return gA; case 'B': return gB; case 'C': return gC; case 'D': return gD;
    case 'E': return gE; case 'F': return gF; case 'G': return gG; case 'H': return gH;
    case 'I': return gI; case 'J': return gJ; case 'K': return gK; case 'L': return gL;
    case 'M': return gM; case 'N': return gN; case 'O': return gO; case 'P': return gP;
    case 'Q': return gQ; case 'R': return gR; case 'S': return gS; case 'T': return gT;
    case 'U': return gU; case 'V': return gV; case 'W': return gW; case 'X': return gX;
    case 'Y': return gY; case 'Z': return gZ;
    case '.': return dot; case '%': return pct; case ':': return col; case '/': return sla;
    case '-': return dsh; case '>': return gt;
    default: return sp;
    }
}

int perf_overlay_raster(unsigned char* rgba, int w, int h)
{
    char text[1024];
    double t;
    int x, y, row, col;
    const char* p;
    if (!rgba || w < 64 || h < 16) return 0;
    t = now_sec();
    if (g.last_raster != 0.0 && t - g.last_raster < 0.20) return 0;
    g.last_raster = t;
    memset(rgba, 0, (size_t)w * (size_t)h * 4u);
    perf_overlay_text(text, (int)sizeof text);
    x = 4; y = 4; p = text;
    while (*p && y + 8 < h) {
        if (*p == '\n') { x = 4; y += 10; p++; continue; }
        if (x + 8 < w) {
            const unsigned char* bits = glyph(*p);
            for (row = 0; row < 8; row++) {
                for (col = 0; col < 8; col++) {
                    if (bits[row] & (0x80u >> col)) {
                        unsigned char* px = rgba + ((y + row) * w + (x + col)) * 4;
                        px[0] = 230; px[1] = 235; px[2] = 240; px[3] = 255;
                    }
                }
            }
        }
        x += 8;
        p++;
    }
    return 1;
}
