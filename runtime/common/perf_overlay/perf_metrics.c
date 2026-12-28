/* perf_metrics.c -- see perf_metrics.h.
 *
 *            CPU                 GPU                          temperatures        RAM
 * Linux      /proc/stat          NVML; amdgpu sysfs;          hwmon; NVML         /proc/self/statm
 *                                DRM fdinfo (Intel and others)
 * Windows    GetSystemTimes      NVML; "GPU Engine" counters  NVML (GPU)          working set
 * Android    this process        kgsl or Mali sysfs           thermal zones       /proc/self/statm
 *
 * Android does not let an app read the CPU load of the whole phone, so there the
 * figure is the game's own share of all cores. */
#include "perf_metrics.h"
#include "perf_panel.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <time.h>
#include <unistd.h>
#endif

const char* perf_metrics_root = "";
static uint32_t s_vendor, s_device;
static int s_found;                 /* the sources below were looked for */

static float percent(double part, double whole)
{
    const double p = whole > 0.0 ? 100.0 * part / whole : 0.0;
    return p < 0.0 ? 0.0f : p > 100.0 ? 100.0f : (float)p;
}

/* ---- NVIDIA ------------------------------------------------------------- */
#ifndef __ANDROID__
typedef struct { char legacy[16]; unsigned domain, bus, device, pci_id, subsystem; char id[32]; } nvml_pci;
typedef struct { unsigned gpu, memory; } nvml_use;
static struct {
    void* dev;
    int (*use)(void*, nvml_use*);
    int (*temperature)(void*, int, unsigned*);
} s_nvml;

static void* library(const char* windows, const char* unix_name)
{
#ifdef _WIN32
    (void)unix_name;
    return (void*)LoadLibraryExA(windows, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
#else
    (void)windows;
    return dlopen(unix_name, RTLD_LAZY | RTLD_LOCAL);
#endif
}

static void* symbol(void* lib, const char* name)
{
#ifdef _WIN32
    return (void*)GetProcAddress((HMODULE)lib, name);
#else
    return dlsym(lib, name);
#endif
}

static void nvml_find(void)
{
    void* lib;
    int (*init)(void);
    int (*count)(unsigned*);
    int (*by_index)(unsigned, void**);
    int (*pci)(void*, nvml_pci*);
    unsigned n = 0, i;
    if ((s_vendor && s_vendor != 0x10DEu) || perf_metrics_root[0]) return;
    if (!(lib = library("nvml.dll", "libnvidia-ml.so.1"))) return;
    *(void**)&init = symbol(lib, "nvmlInit_v2");
    *(void**)&count = symbol(lib, "nvmlDeviceGetCount_v2");
    *(void**)&by_index = symbol(lib, "nvmlDeviceGetHandleByIndex_v2");
    *(void**)&pci = symbol(lib, "nvmlDeviceGetPciInfo_v3");
    *(void**)&s_nvml.use = symbol(lib, "nvmlDeviceGetUtilizationRates");
    *(void**)&s_nvml.temperature = symbol(lib, "nvmlDeviceGetTemperature");
    if (!init || !count || !by_index || !pci || !s_nvml.use || !s_nvml.temperature) return;
    if (init() != 0 || count(&n) != 0) return;
    for (i = 0; i < n && !s_nvml.dev; i++) {
        void* dev = NULL;
        nvml_pci info;
        memset(&info, 0, sizeof info);
        if (by_index(i, &dev) == 0 && pci(dev, &info) == 0 && (!s_device || info.pci_id >> 16 == s_device))
            s_nvml.dev = dev;
    }
}

static void nvml_sample(perf_metrics* m)
{
    nvml_use use;
    unsigned c = 0;
    if (!s_nvml.dev) return;
    if (s_nvml.use(s_nvml.dev, &use) == 0 && use.gpu <= 100u) m->gpu = (float)use.gpu;
    if (s_nvml.temperature(s_nvml.dev, 0, &c) == 0 && c > 0u && c < 150u) m->gpu_c = (float)c;
}
#endif

#ifdef _WIN32
/* ---- Windows ------------------------------------------------------------ */
typedef struct { DWORD status; union { LONG l; double d; LONGLONG ll; void* p; } v; } pdh_value;
typedef struct { WCHAR* name; pdh_value value; } pdh_item;
typedef struct {
    DWORD cb, faults; SIZE_T peak, working_set, a, b, c, d, pagefile, peak_pagefile;
} memory_counters;
static struct {
    HANDLE query, counter;
    LONG (WINAPI *collect)(HANDLE);
    LONG (WINAPI *array)(HANDLE, DWORD, DWORD*, DWORD*, pdh_item*);
    pdh_item* items;
    DWORD bytes;
    int ready;
} s_pdh;
static ULONGLONG s_idle, s_total;
static int s_have_cpu;

static void find_sources(void)
{
    void* lib;
    LONG (WINAPI *open)(const WCHAR*, DWORD_PTR, HANDLE*);
    LONG (WINAPI *add)(HANDLE, const WCHAR*, DWORD_PTR, HANDLE*);
    WCHAR path[128];
    nvml_find();
    if (s_nvml.dev || !(lib = library("pdh.dll", NULL))) return;
    /* What Task Manager shows as "GPU": the busy time of the 3D engine. */
    *(void**)&open = symbol(lib, "PdhOpenQueryW");
    *(void**)&add = symbol(lib, "PdhAddEnglishCounterW");
    *(void**)&s_pdh.collect = symbol(lib, "PdhCollectQueryData");
    *(void**)&s_pdh.array = symbol(lib, "PdhGetFormattedCounterArrayW");
    if (!open || !add || !s_pdh.collect || !s_pdh.array || open(NULL, 0, &s_pdh.query) != 0) return;
    wsprintfW(path, L"\\GPU Engine(pid_%lu_*engtype_3D)\\Utilization Percentage", GetCurrentProcessId());
    s_pdh.ready = add(s_pdh.query, path, 0, &s_pdh.counter) == 0 && s_pdh.collect(s_pdh.query) == 0;
}

static ULONGLONG ticks(FILETIME t) { return ((ULONGLONG)t.dwHighDateTime << 32) | t.dwLowDateTime; }

void perf_metrics_restart(void) { s_have_cpu = 0; }

void perf_metrics_sample(perf_metrics* m)
{
    static BOOL (WINAPI *memory)(HANDLE, memory_counters*, DWORD);
    FILETIME idle, kernel, user;
    memory_counters mem;
    m->cpu = m->gpu = m->cpu_c = m->gpu_c = m->ram_mb = PERF_NA;
    if (!s_found) {
        s_found = 1;
        find_sources();
        *(void**)&memory = symbol((void*)GetModuleHandleA("kernel32.dll"), "K32GetProcessMemoryInfo");
    }
    if (GetSystemTimes(&idle, &kernel, &user)) {
        const ULONGLONG i = ticks(idle), t = ticks(kernel) + ticks(user);   /* kernel includes idle */
        m->cpu = s_have_cpu && t > s_total ? percent((double)(t - s_total) - (double)(i - s_idle), (double)(t - s_total))
                                           : PERF_PENDING;
        s_idle = i; s_total = t; s_have_cpu = 1;
    }
    nvml_sample(m);
    if (s_pdh.ready && s_pdh.collect(s_pdh.query) == 0) {
        DWORD bytes = s_pdh.bytes, n = 0, k;
        LONG r = s_pdh.array(s_pdh.counter, 0x200 /* PDH_FMT_DOUBLE */, &bytes, &n, s_pdh.items);
        if (r == (LONG)0x800007D2 /* PDH_MORE_DATA */) {
            pdh_item* bigger = (pdh_item*)realloc(s_pdh.items, bytes);
            if (bigger) {
                s_pdh.items = bigger; s_pdh.bytes = bytes;
                r = s_pdh.array(s_pdh.counter, 0x200, &bytes, &n, s_pdh.items);
            }
        }
        if (r == 0 && n) {
            double sum = 0.0;
            for (k = 0; k < n; k++) if (s_pdh.items[k].value.status <= 1) sum += s_pdh.items[k].value.v.d;
            m->gpu = percent(sum, 100.0);
        }
    }
    memset(&mem, 0, sizeof mem);
    mem.cb = sizeof mem;
    if (memory && memory(GetCurrentProcess(), &mem, sizeof mem))
        m->ram_mb = (float)((double)mem.working_set / 1048576.0);
}

#else
/* ---- Linux and Android -------------------------------------------------- */
static char s_cpu_temp[320], s_gpu_temp[320], s_gpu_busy[320];
static double s_prev_busy, s_prev_total, s_prev_engine, s_prev_wall;
static int s_have_cpu, s_have_engine;

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static int read_text(const char* path, char* out, size_t cap)
{
    FILE* f = fopen(path, "r");
    size_t n;
    if (!f) return 0;
    n = fread(out, 1, cap - 1, f);
    fclose(f);
    while (n && (out[n - 1] == '\n' || out[n - 1] == ' ')) n--;
    out[n] = 0;
    return n > 0;
}

/* Sensors report thousandths of a degree, some phones tenths or whole ones. */
static float read_temperature(const char* path)
{
    char t[32];
    double c;
    if (!path[0] || !read_text(path, t, sizeof t)) return PERF_NA;
    c = atof(t);
    if (c > 1000.0) c /= 1000.0;
    else if (c > 150.0) c /= 10.0;
    return c > 0.0 && c < 150.0 ? (float)c : PERF_NA;
}

#ifdef __ANDROID__
static void find_sources(void)
{
    static const char* const busy[] = {
        "/sys/class/kgsl/kgsl-3d0/gpu_busy_percentage", "/sys/kernel/gpu/gpu_busy",
        "/sys/class/misc/mali0/device/utilization", "/sys/kernel/ged/hal/gpu_utilization",
    };
    char path[320], text[96];
    int i;
    for (i = 0; i < 4 && !s_gpu_busy[0]; i++) {
        snprintf(path, sizeof path, "%s%s", perf_metrics_root, busy[i]);
        if (read_text(path, text, sizeof text)) snprintf(s_gpu_busy, sizeof s_gpu_busy, "%s", path);
    }
    for (i = 0; i < 100 && !(s_cpu_temp[0] && s_gpu_temp[0]); i++) {
        char value[340];
        char* into;
        snprintf(path, sizeof path, "%s/sys/class/thermal/thermal_zone%d", perf_metrics_root, i);
        snprintf(value, sizeof value, "%s/type", path);
        if (!read_text(value, text, sizeof text)) continue;
        into = strstr(text, "gpu") || strstr(text, "GPU") ? s_gpu_temp
             : strstr(text, "cpu") || strstr(text, "CPU") ? s_cpu_temp : NULL;
        snprintf(value, sizeof value, "%s/temp", path);
        if (into && !into[0] && read_temperature(value) > 0.0f) snprintf(into, sizeof s_cpu_temp, "%.319s", value);
    }
}
#else
static void hwmon_find(const char* dir, int gpu)
{
    static const char* const cpus[] = { "k10temp", "coretemp", "zenpower", "cpu_thermal" };
    char path[320], name[64];
    DIR* d = opendir(dir);
    struct dirent* e;
    size_t i;
    if (!d) return;
    while ((e = readdir(d)) != NULL) {
        if (strncmp(e->d_name, "hwmon", 5) != 0) continue;
        snprintf(path, sizeof path, "%.200s/%.32s/name", dir, e->d_name);
        if (!read_text(path, name, sizeof name)) continue;
        snprintf(path, sizeof path, "%.200s/%.32s/temp1_input", dir, e->d_name);
        if (read_temperature(path) < 0.0f) continue;
        if (gpu) { if (!s_gpu_temp[0]) memcpy(s_gpu_temp, path, sizeof path); }
        else for (i = 0; i < 4; i++)
            if (!s_cpu_temp[0] && strcmp(name, cpus[i]) == 0) memcpy(s_cpu_temp, path, sizeof path);
    }
    closedir(d);
}

static void find_sources(void)
{
    char dir[256], path[320], text[32];
    int i;
    snprintf(dir, sizeof dir, "%s/sys/class/hwmon", perf_metrics_root);
    hwmon_find(dir, 0);
    nvml_find();
    for (i = 0; i < 16 && !s_nvml.dev; i++) {
        snprintf(dir, sizeof dir, "%s/sys/class/drm/card%d/device", perf_metrics_root, i);
        snprintf(path, sizeof path, "%s/vendor", dir);
        if (!read_text(path, text, sizeof text)) continue;
        if (s_vendor && strtoul(text, NULL, 0) != s_vendor) continue;
        snprintf(path, sizeof path, "%s/device", dir);
        if (s_device && (!read_text(path, text, sizeof text) || strtoul(text, NULL, 0) != s_device)) continue;
        snprintf(path, sizeof path, "%s/gpu_busy_percent", dir);
        if (read_text(path, text, sizeof text)) memcpy(s_gpu_busy, path, sizeof path);
        snprintf(path, sizeof path, "%s/hwmon", dir);
        hwmon_find(path, 1);
        break;
    }
}

/* Nanoseconds of 3D work this process gave the GPU, from the DRM driver
 * (Documentation/gpu/drm-usage-stats.rst). Negative when it does not say. */
static double drm_engine_ns(void)
{
    char dir[256], path[320], text[2048], seen[16][24];
    double sum = -1.0;
    int nseen = 0, i;
    DIR* d;
    struct dirent* e;
    snprintf(dir, sizeof dir, "%s/proc/self/fdinfo", perf_metrics_root);
    if (!(d = opendir(dir))) return -1.0;
    while ((e = readdir(d)) != NULL) {
        const char *engine, *id;
        char client[24] = "";
        if (e->d_name[0] == '.') continue;
        snprintf(path, sizeof path, "%s/%.32s", dir, e->d_name);
        if (!read_text(path, text, sizeof text)) continue;
        if (!(engine = strstr(text, "drm-engine-render:")) && !(engine = strstr(text, "drm-engine-gfx:"))) continue;
        /* Several descriptors can belong to the same client. */
        if ((id = strstr(text, "drm-client-id:")) != NULL) sscanf(id + 14, " %23s", client);
        for (i = 0; i < nseen && strcmp(seen[i], client) != 0; i++) {}
        if (i < nseen) continue;
        if (nseen < 16) memcpy(seen[nseen++], client, sizeof client);
        sum = (sum < 0.0 ? 0.0 : sum) + strtod(strchr(engine, ':') + 1, NULL);
    }
    closedir(d);
    return sum;
}
#endif

void perf_metrics_restart(void) { s_have_cpu = s_have_engine = 0; }

void perf_metrics_sample(perf_metrics* m)
{
    char path[320], text[1024];
    const double now = seconds();
    double busy = 0.0, total = 0.0;
    int ok = 0;
    m->cpu = m->gpu = m->cpu_c = m->gpu_c = m->ram_mb = PERF_NA;
    if (!s_found) { s_found = 1; find_sources(); }

#ifdef __ANDROID__
    snprintf(path, sizeof path, "%s/proc/self/stat", perf_metrics_root);
    if (read_text(path, text, sizeof text)) {
        unsigned long long user, sys;
        const char* p = strrchr(text, ')');   /* the name may contain spaces */
        ok = p && sscanf(p + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &user, &sys) == 2;
        if (ok) {
            busy = (double)(user + sys) / (double)sysconf(_SC_CLK_TCK);
            total = now * (double)sysconf(_SC_NPROCESSORS_CONF);
        }
    }
#else
    snprintf(path, sizeof path, "%s/proc/stat", perf_metrics_root);
    if (read_text(path, text, sizeof text)) {
        unsigned long long v[8] = { 0 };
        int i;
        ok = sscanf(text, "cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                    &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) >= 4;
        for (i = 0; i < 8; i++) total += (double)v[i];
        busy = total - (double)v[3] - (double)v[4];
    }
#endif
    if (ok) {
        m->cpu = s_have_cpu && total > s_prev_total ? percent(busy - s_prev_busy, total - s_prev_total) : PERF_PENDING;
        s_prev_busy = busy; s_prev_total = total; s_have_cpu = 1;
    }

    snprintf(path, sizeof path, "%s/proc/self/statm", perf_metrics_root);
    if (read_text(path, text, sizeof text)) {
        unsigned long long pages = 0;
        if (sscanf(text, "%*u %llu", &pages) == 1 && pages)
            m->ram_mb = (float)((double)pages * (double)sysconf(_SC_PAGESIZE) / 1048576.0);
    }
    m->cpu_c = read_temperature(s_cpu_temp);
    m->gpu_c = read_temperature(s_gpu_temp);
    if (s_gpu_busy[0] && read_text(s_gpu_busy, text, sizeof text)) m->gpu = percent(atof(text), 100.0);
#ifndef __ANDROID__
    nvml_sample(m);
    if (m->gpu < 0.0f) {
        const double ns = drm_engine_ns();
        if (ns >= 0.0) {
            m->gpu = s_have_engine && now > s_prev_wall ? percent((ns - s_prev_engine) * 1e-9, now - s_prev_wall) : PERF_PENDING;
            s_prev_engine = ns; s_prev_wall = now; s_have_engine = 1;
        }
    }
#endif
}
#endif

void perf_metrics_set_gpu(uint32_t vendor, uint32_t device) { s_vendor = vendor; s_device = device; }
