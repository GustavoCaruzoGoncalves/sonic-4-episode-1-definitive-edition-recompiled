// Android entry. SDLActivity calls SDL_main on a Java thread whose stack is
// too small for recompiled PPU call chains. The game main runs on a native
// thread with the same 256 MiB reservation the Windows module uses.
#define SDL_MAIN_HANDLED 1
#include <SDL2/SDL.h>

#include <android/log.h>
#include <atomic>
#include <cstdint>
#include <dirent.h>
#include <fcntl.h>
#include <jni.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <dlfcn.h>
#include <sys/resource.h>
#include <errno.h>
#include <sched.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#include "auto_graphics.h"
#include "glyphs.h"
#include "motion.h"
#include "perf_overlay.h"
#include "quick_menu.h"
#include "../../../common/controls/press_latch.h"
#include "ultrawide.h"

/* The edition this runtime was compiled for: runtime/regions/Region.cmake. */
#ifndef SONIC4_TITLE_ID
#define SONIC4_TITLE_ID "NPEB00153"
#endif

extern "C" int main(int argc, char** argv);

namespace {
constexpr size_t kGameStack = 256u * 1024u * 1024u;

struct Launch {
    int argc;
    char** argv;
    int rc;
};

void* game_thread(void* arg)
{
    auto* launch = static_cast<Launch*>(arg);
    launch->rc = main(launch->argc, launch->argv);
    return nullptr;
}

void set_default(const char* key, const char* value)
{
    const char* current = getenv(key);
    if (!current || !current[0]) setenv(key, value, 0);
}

/* files/bench.env lines are KEY=VALUE. Applied before the defaults so a
 * benchmark can turn the overlay off or select a present path without a
 * second native build. Absent file changes nothing. */
void load_bench_env(const char* root)
{
    char path[1200];
    snprintf(path, sizeof path, "%s/bench.env", root);
    FILE* f = fopen(path, "r");
    if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char* p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\r' || *p == 0) continue;
        char* eq = strchr(p, '=');
        if (!eq || eq == p) continue;
        *eq = 0;
        char* v = eq + 1;
        size_t n = strlen(v);
        while (n && (v[n - 1] == '\n' || v[n - 1] == '\r' || v[n - 1] == ' ')) v[--n] = 0;
        setenv(p, v, 1);
        fprintf(stderr, "[android] bench.env %s=%s\n", p, v);
    }
    fclose(f);
}

/* stdout/stderr go through a pipe: everything lands in files/sonic4.log, and
 * the few lines that tell whether a session is healthy (audio notify key,
 * stops, errors) are copied to logcat, which works on non-debuggable builds. */
int g_log_file = -1;
int g_log_pipe = -1;

bool log_line_is_key(const char* s)
{
    return strstr(s, "SetNotifyEventQueue") || strstr(s, "[android]") ||
           strstr(s, "[native-blocked]") || strstr(s, "[native-stop]") ||
           strstr(s, "[RSX vulkan]") ||
           strstr(s, "[frame-cost]") || strstr(s, "[frame-time]") ||
           strstr(s, "[video]") ||
           strstr(s, "[trophy]") || strstr(s, "sceNpTrophy") ||
           strstr(s, "PAD_REPLAY") ||
           strstr(s, "FATAL") || strstr(s, "fatal") || strstr(s, "error");
}

void* log_tee_main(void*)
{
    char buf[4096];
    char line[1024];
    size_t used = 0;
    for (;;) {
        const ssize_t n = read(g_log_pipe, buf, sizeof buf);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            break;
        }
        for (ssize_t off = 0; off < n;) {
            const ssize_t w = write(g_log_file, buf + off, (size_t)(n - off));
            if (w <= 0) break;
            off += w;
        }
        for (ssize_t i = 0; i < n; i++) {
            const char c = buf[i];
            if (c == '\n' || used == sizeof line - 1) {
                line[used] = 0;
                if (used && log_line_is_key(line))
                    __android_log_write(ANDROID_LOG_INFO, "sonic4", line);
                used = 0;
            } else {
                line[used++] = c;
            }
        }
    }
    return nullptr;
}

std::atomic<int> g_sample_stop{0};

void* thread_sample_main(void*)
{
    struct Sample {
        int tid;
        unsigned long long ticks;
        char name[32];
    };
    Sample prev[64];
    int nprev = 0;
    while (!g_sample_stop.load(std::memory_order_relaxed)) {
        sleep(1);
        if (g_sample_stop.load(std::memory_order_relaxed)) break;
        DIR* d = opendir("/proc/self/task");
        if (!d) continue;
        Sample cur[64];
        int n = 0;
        struct dirent* ent;
        while ((ent = readdir(d)) && n < 64) {
            if (ent->d_name[0] < '0' || ent->d_name[0] > '9') continue;
            char path[96];
            snprintf(path, sizeof path, "/proc/self/task/%s/stat", ent->d_name);
            FILE* f = fopen(path, "r");
            if (!f) continue;
            char line[256];
            unsigned long long ut = 0, st = 0;
            if (fgets(line, sizeof line, f)) {
                char* rp = strrchr(line, ')');
                if (rp && sscanf(rp + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu",
                                 &ut, &st) == 2) {
                    cur[n].tid = atoi(ent->d_name);
                    cur[n].ticks = ut + st;
                    cur[n].name[0] = 0;
                    snprintf(path, sizeof path, "/proc/self/task/%s/comm", ent->d_name);
                    FILE* c = fopen(path, "r");
                    if (c) {
                        if (fgets(cur[n].name, sizeof cur[n].name, c)) {
                            size_t L = strlen(cur[n].name);
                            if (L && cur[n].name[L - 1] == '\n') cur[n].name[L - 1] = 0;
                        }
                        fclose(c);
                    }
                    n++;
                }
            }
            fclose(f);
        }
        closedir(d);
        long hz = sysconf(_SC_CLK_TCK);
        if (hz < 1) hz = 100;
        for (int i = 0; i < n; i++) {
            unsigned long long before = 0;
            for (int j = 0; j < nprev; j++)
                if (prev[j].tid == cur[i].tid) { before = prev[j].ticks; break; }
            if (nprev && cur[i].ticks > before) {
                double ms = (double)(cur[i].ticks - before) * 1000.0 / (double)hz;
                if (ms >= 10.0)
                    fprintf(stderr, "[thread] tid=%d %s cpu_ms=%.0f\n", cur[i].tid, cur[i].name, ms);
            }
        }
        fflush(stderr);
        nprev = n;
        if (n) memcpy(prev, cur, (size_t)n * sizeof(Sample));
    }
    return nullptr;
}
}

/* Write a file of the APK to `path`, unless it is there already. */
static bool copy_asset(const char* name, const char* path)
{
    size_t size = 0;
    void* data = SDL_LoadFile(name, &size);
    if (!data) { SDL_ClearError(); return false; }
    size_t have = 0;
    void* old = SDL_LoadFile(path, &have);
    bool ok = old && have == size && !memcmp(old, data, size);
    SDL_free(old);
    if (!ok) {
        FILE* f = fopen(path, "wb");
        ok = f && fwrite(data, 1, size, f) == size;
        if (f && fclose(f) != 0) ok = false;
    }
    SDL_free(data);
    SDL_ClearError();
    return ok;
}

extern "C" __attribute__((visibility("default"))) int SDL_main(int argc, char** argv)
{
    /* The game ends in exit(). What was registered after this runs as always; then the process is
     * gone, before the destructors of the system's libraries take away what their threads and
     * the game's still use ("pthread_mutex_lock called on a destroyed mutex"). */
    atexit([] { fflush(nullptr); _exit(0); });
    char root[1024];
    const char* internal = SDL_AndroidGetInternalStoragePath();
    if (!internal || !internal[0]) internal = "/data/local/tmp/sonic4";
    snprintf(root, sizeof root, "%s", internal);
    setenv("TMPDIR", root, 0);
    char path[1200];
    snprintf(path, sizeof path, "%s/dev_hdd0", root);
    set_default("PS3_HDD0_ROOT", path);
    snprintf(path, sizeof path, "%s/dev_hdd1", root);
    set_default("PS3_HDD1_ROOT", path);
    snprintf(path, sizeof path, "%s/dev_flash2", root);
    set_default("PS3_FLASH2_ROOT", path);
    snprintf(path, sizeof path, "%s/dev_flash3", root);
    set_default("PS3_FLASH3_ROOT", path);
    snprintf(path, sizeof path, "%s/vfs", root);
    set_default("PS3_VFS_ROOT", path);
    snprintf(path, sizeof path, "%s/gamedata", root);
    mkdir(path, 0755);
    set_default("PS3_GAMEDATA_ROOT", path);
    snprintf(path, sizeof path, "%s/platform_runtime.ini", root);
    if (access(path, R_OK) == 0) set_default("PS3RECOMP_KEYS_FILE", path);
    snprintf(path, sizeof path, "%s/spirv_cache", root);
    mkdir(path, 0755);
    set_default("PS3RECOMP_SPIRV_CACHE", path);
    snprintf(path, sizeof path, "%s/ps3recomp_pipeline.cache", root);
    set_default("PS3RECOMP_VK_PIPELINE_CACHE", path);
    /* SDL looks for a relative name in the internal folder before the APK, so a
     * copy under the asset's own name would hide the list of a later update. */
    snprintf(path, sizeof path, "%s/pipeline_seed.list", root);
    remove(path);
    snprintf(path, sizeof path, "%s/shipped_pipelines.list", root);
    if (copy_asset("pipeline_seed.list", path)) set_default("PS3RECOMP_VK_PIPELINE_SEED", path);
    set_default("PS3RECOMP_VK_WINDOW", "1");
    set_default("PS3RECOMP_VK_FPS", "0");
    set_default("PS3RECOMP_VK_GUEST_PROGRAMS", "1");
    set_default("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILES", "1");
    set_default("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE5", "1");
    set_default("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE7", "1");
    set_default("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE9", "1");
    set_default("PS3RECOMP_RSX_EXPERIMENTAL_LINEAR_TILE10", "1");
    set_default("PS3RECOMP_AUDIO_EXPERIMENTAL_DOWNMIXER1", "1");
    set_default("PS3RECOMP_AUDIO_EXPERIMENTAL_SUPPRESS_NOTIFY", "0");
    set_default("VK_DRAW_BATCH", "1");
    set_default("PS3_LANG", "en");
    set_default("PS3_ENTER_BUTTON", "cross");
    set_default("SDL_IOS_ORIENTATIONS", "LandscapeLeft LandscapeRight");
    set_default("PS3RECOMP_VK_FULLSCREEN", "1");
    load_bench_env(root);
    /* Optional override for USB tests: the release APK is not debuggable, so
     * internal files/bench.env cannot be rewritten from adb. */
    {
        const char* ext = SDL_AndroidGetExternalStoragePath();
        if (ext && ext[0]) load_bench_env(ext);
    }
    set_default("PS3_PRIO_START", "1");
    set_default("RSX_VK_PRESENT_MODE", "mailbox");
    set_default("PS3RECOMP_VK_DIRECT_PRESENT", "1");
    /* One present per flip: presenting again after the flip-time present could show
     * a swapchain image that has not been drawn yet. */
    set_default("PS3RECOMP_RSX_SINGLE_PRESENT", "1");
    snprintf(path, sizeof path, "%s/perf_overlay.conf", root);
    set_default("PS3RECOMP_OVERLAY_CONFIG", path);
    snprintf(path, sizeof path, "%s/Config/launcher_config.toml", root);
    set_default("SONIC4_CONFIG_FILE", path);
    snprintf(path, sizeof path, "%s/glyphs.conf", root);
    set_default("SONIC4_GLYPHS_CONF", path);
    set_default("PS3_NATIVE_CONTENT_ID", SONIC4_TITLE_ID);
    set_default("PS3_TITLE", "Sonic the Hedgehog 4 Episode I");
    set_default("PAD_NO_HOST", "1");
    snprintf(path, sizeof path, "%s/sonic4.log", root);
    int logfd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (logfd >= 0) {
        int fds[2];
        if (pipe(fds) == 0) {
            g_log_file = logfd;
            g_log_pipe = fds[0];
            dup2(fds[1], STDOUT_FILENO);
            dup2(fds[1], STDERR_FILENO);
            close(fds[1]);
            pthread_t tee;
            if (pthread_create(&tee, nullptr, log_tee_main, nullptr) == 0) pthread_detach(tee);
        } else {
            dup2(logfd, STDOUT_FILENO);
            dup2(logfd, STDERR_FILENO);
            if (logfd > STDERR_FILENO) close(logfd);
        }
        setvbuf(stdout, nullptr, _IOLBF, 0);
        setvbuf(stderr, nullptr, _IOLBF, 0);
    }
    __android_log_print(ANDROID_LOG_INFO, "sonic4", "log=%s", path);
    fprintf(stderr, "[android] internal=%s hdd0=%s\n", root, getenv("PS3_HDD0_ROOT"));
    fprintf(stderr, "[android] replay=%s overlay=%s direct=%s sample=%s\n",
            getenv("PAD_REPLAY") ? getenv("PAD_REPLAY") : "off",
            getenv("PS3RECOMP_OVERLAY_CONFIG"),
            getenv("PS3RECOMP_VK_DIRECT_PRESENT") ? getenv("PS3RECOMP_VK_DIRECT_PRESENT") : "off",
            getenv("PS3RECOMP_THREAD_SAMPLE") ? getenv("PS3RECOMP_THREAD_SAMPLE") : "off");
    fflush(stderr);

    pthread_attr_t attr;
    pthread_attr_init(&attr);
    int stack_rc = pthread_attr_setstacksize(&attr, kGameStack);
    pthread_t thread;
    pthread_t sampler;
    int sampling = 0;
    const char* sample = getenv("PS3RECOMP_THREAD_SAMPLE");
    if (sample && sample[0] == '1')
        sampling = pthread_create(&sampler, nullptr, thread_sample_main, nullptr) == 0;
    Launch launch{argc, argv, 1};
    int rc = -1;
    if (stack_rc == 0)
        rc = pthread_create(&thread, &attr, game_thread, &launch);
    pthread_attr_destroy(&attr);
    if (rc != 0) {
        fprintf(stderr, "[android] 256 MiB game stack was refused (%d); using the SDL thread\n", rc);
        fflush(stderr);
        return main(argc, argv);
    }
    pthread_join(thread, nullptr);
    if (sampling) {
        g_sample_stop.store(1, std::memory_order_relaxed);
        pthread_join(sampler, nullptr);
    }
    return launch.rc;
}

namespace {
// Linux sched_attr, SCHED_ATTR_SIZE_VER1 layout; bionic has no wrapper.
struct SchedAttr {
    uint32_t size;
    uint32_t sched_policy;
    uint64_t sched_flags;
    int32_t sched_nice;
    uint32_t sched_priority;
    uint64_t sched_runtime;
    uint64_t sched_deadline;
    uint64_t sched_period;
    uint32_t sched_util_min;
    uint32_t sched_util_max;
};
constexpr uint64_t kSchedKeepPolicy = 0x08;
constexpr uint64_t kSchedKeepParams = 0x10;
constexpr uint64_t kSchedUtilClampMin = 0x20;

// Comma-separated name prefixes; a trailing space in an entry is significant.
bool role_matches(const char* name, const char* list)
{
    const char* p = list;
    while (*p) {
        const char* end = strchr(p, ',');
        const size_t n = end ? (size_t)(end - p) : strlen(p);
        if (n && strncmp(name, p, n) == 0) return true;
        if (!end) break;
        p = end + 1;
    }
    return false;
}

int env_int(const char* key, int fallback, int base = 10)
{
    const char* v = getenv(key);
    if (!v || !v[0]) return fallback;
    return (int)strtol(v, nullptr, base);
}

/* On 8-core heterogeneous Android SoCs (e.g. Poco F7: 2 little + 3 mid + 2 big + 1 prime),
 * pinning PPU/video/SPU worker threads to the top 3 high-index cores (cpu5-7 = 0xe0) avoids
 * both little cores and mid-cluster touch-boost/WALT frequency dips. Explicit env overrides. */
int default_perf_affinity_mask()
{
    static int cached = -1;
    if (cached >= 0) return cached;
    const long n = sysconf(_SC_NPROCESSORS_CONF);
    if (n >= 4 && n <= 16) {
        long freqs[16];
        long min_f = 0, max_f = 0;
        int valid = 0;
        for (long c = 0; c < n; c++) {
            freqs[c] = 0;
            char path[96];
            snprintf(path, sizeof path, "/sys/devices/system/cpu/cpu%ld/cpufreq/cpuinfo_max_freq", c);
            FILE* f = fopen(path, "r");
            if (f) {
                if (fscanf(f, "%ld", &freqs[c]) == 1 && freqs[c] > 0) {
                    if (!min_f || freqs[c] < min_f) min_f = freqs[c];
                    if (freqs[c] > max_f) max_f = freqs[c];
                    valid++;
                }
                fclose(f);
            }
        }
        int mask = 0;
        if (valid == n && max_f > min_f) {
            for (long c = 0; c < n; c++)
                if (freqs[c] > min_f) mask |= (1 << c);
        }
        if (mask == 0 && n >= 8) {
            mask = (1 << (n - 1)) | (1 << (n - 2)) | (1 << (n - 3)) | (1 << (n - 4));
        }
        cached = mask;
    } else {
        cached = 0;
    }
    return cached;
}

int default_little_affinity_mask()
{
    static int cached = -1;
    if (cached >= 0) return cached;
    const long n = sysconf(_SC_NPROCESSORS_CONF);
    const int big = default_perf_affinity_mask();
    if (n >= 4 && n <= 16 && big > 0) {
        const int all = (1 << n) - 1;
        const int little = all & ~big;
        cached = (__builtin_popcount((unsigned)little) >= 4) ? little : 0;
    } else {
        cached = 0;
    }
    return cached;
}

/* Fast and slow cores of one design (all Cortex-A53, say) differ only in clock. */
bool cores_share_design()
{
    static int cached = -1;
    if (cached >= 0) return cached != 0;
    cached = 0;
    FILE* f = fopen("/proc/cpuinfo", "r");
    if (!f) return false;
    char line[256];
    unsigned first = 0, part = 0;
    bool any = false, same = true;
    while (fgets(line, sizeof line, f)) {
        const char* v = strncmp(line, "CPU part", 8) == 0 ? strchr(line, ':') : nullptr;
        if (!v || sscanf(v + 1, "%x", &part) != 1) continue;
        if (!any) { any = true; first = part; }
        same = same && part == first;
    }
    fclose(f);
    cached = any && same;
    return cached != 0;
}

bool is_audio_bg_thread(const char* name)
{
    if (!name) return false;
    return strstr(name, "CriThread") != nullptr ||
           strstr(name, "CRI Server") != nullptr ||
           strstr(name, "CriSr") != nullptr ||
           strstr(name, "_cellsurMix") != nullptr ||
           strstr(name, "_sys_mixer") != nullptr ||
           strcmp(name, "audio mix") == 0 ||
           strncmp(name, "spu ", 4) == 0;
}
}

#include <dlfcn.h>
#include <mutex>
#include <time.h>

namespace {
struct APerformanceHintManager;
struct APerformanceHintSession;
using pfn_adpf_get_mgr = APerformanceHintManager* (*)();
using pfn_adpf_create = APerformanceHintSession* (*)(APerformanceHintManager*, const int32_t*, size_t, int64_t);
using pfn_adpf_report = int (*)(APerformanceHintSession*, int64_t);
using pfn_adpf_set_threads = int (*)(APerformanceHintSession*, const int32_t*, size_t);
using pfn_adpf_close = void (*)(APerformanceHintSession*);

std::mutex g_adpf_mu;
pfn_adpf_get_mgr g_adpf_get_mgr = nullptr;
pfn_adpf_create g_adpf_create = nullptr;
pfn_adpf_report g_adpf_report = nullptr;
pfn_adpf_set_threads g_adpf_set_threads = nullptr;
pfn_adpf_close g_adpf_close = nullptr;
APerformanceHintManager* g_adpf_mgr = nullptr;
APerformanceHintSession* g_adpf_sess[8] = {};
size_t g_adpf_nsess = 0;
int32_t g_adpf_tids[16];
size_t g_adpf_ntids = 0;
int g_adpf_inited = 0;
int64_t g_adpf_last_ns = 0;

void adpf_init_locked()
{
    if (g_adpf_inited) return;
    g_adpf_inited = 1;
    void* lib = dlopen("libandroid.so", RTLD_NOW);
    if (!lib) { fprintf(stderr, "[android-adpf] dlopen libandroid.so failed\n"); return; }
    g_adpf_get_mgr = (pfn_adpf_get_mgr)dlsym(lib, "APerformanceHint_getManager");
    g_adpf_create = (pfn_adpf_create)dlsym(lib, "APerformanceHint_createSession");
    g_adpf_report = (pfn_adpf_report)dlsym(lib, "APerformanceHint_reportActualWorkDuration");
    g_adpf_set_threads = (pfn_adpf_set_threads)dlsym(lib, "APerformanceHint_setThreads");
    g_adpf_close = (pfn_adpf_close)dlsym(lib, "APerformanceHint_closeSession");
    if (g_adpf_get_mgr && g_adpf_create && g_adpf_report) {
        g_adpf_mgr = g_adpf_get_mgr();
        fprintf(stderr, "[android-adpf] mgr=%p setThreads=%p\n", (void*)g_adpf_mgr, (void*)g_adpf_set_threads);
    } else {
        fprintf(stderr, "[android-adpf] unavailable on this Android version\n");
    }
}

void adpf_add_thread(int32_t tid)
{
    std::lock_guard<std::mutex> lk(g_adpf_mu);
    adpf_init_locked();
    if (!g_adpf_mgr) return;
    for (size_t i = 0; i < g_adpf_ntids; ++i)
        if (g_adpf_tids[i] == tid) return;
    if (g_adpf_ntids >= 16) return;
    g_adpf_tids[g_adpf_ntids++] = tid;
    constexpr int64_t kTargetNs = 16666667LL; /* 60 Hz */
    if (!g_adpf_nsess) {
        APerformanceHintSession* s = g_adpf_create(g_adpf_mgr, g_adpf_tids, g_adpf_ntids, kTargetNs);
        if (s) g_adpf_sess[g_adpf_nsess++] = s;
        fprintf(stderr, "[android-adpf] createSession ntids=%zu sess=%p\n", g_adpf_ntids, (void*)s);
    } else if (g_adpf_set_threads) {
        int rc = g_adpf_set_threads(g_adpf_sess[0], g_adpf_tids, g_adpf_ntids);
        fprintf(stderr, "[android-adpf] setThreads ntids=%zu rc=%d\n", g_adpf_ntids, rc);
        if (rc != 0 && g_adpf_nsess < 8) {
            APerformanceHintSession* s = g_adpf_create(g_adpf_mgr, &tid, 1, kTargetNs);
            if (s) g_adpf_sess[g_adpf_nsess++] = s;
            fprintf(stderr, "[android-adpf] fallback createSession tid=%d sess=%p (nsess=%zu)\n",
                    tid, (void*)s, g_adpf_nsess);
        }
    } else if (g_adpf_nsess < 8) {
        APerformanceHintSession* s = g_adpf_create(g_adpf_mgr, &tid, 1, kTargetNs);
        if (s) g_adpf_sess[g_adpf_nsess++] = s;
        fprintf(stderr, "[android-adpf] createSession tid=%d sess=%p (nsess=%zu)\n",
                tid, (void*)s, g_adpf_nsess);
    }
}
}

extern "C" void ps3_android_adpf_frame(void)
{
    static int s_rsx_added = 0;
    if (!s_rsx_added) {
        s_rsx_added = 1;
        adpf_add_thread((int32_t)gettid());
    }
    if (!g_adpf_nsess || !g_adpf_report) return;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    const int64_t now = (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    const int64_t prev = g_adpf_last_ns;
    g_adpf_last_ns = now;
    if (!prev) return;
    int64_t dt = now - prev;
    if (dt < 17500000LL) dt = 17500000LL;
    if (dt > 50000000LL) dt = 50000000LL;
    for (size_t i = 0; i < g_adpf_nsess; ++i)
        if (g_adpf_sess[i]) g_adpf_report(g_adpf_sess[i], dt);
}

/* The threads that build a frame, and the two heavy audio ones, for ps3_android_tune. */
namespace {
std::atomic<int> g_frame_tids[4], g_heavy_audio_tids[4];
void remember(std::atomic<int>* list, int tid)
{
    for (int i = 0; i < 4; ++i) { int none = 0; if (list[i].compare_exchange_strong(none, tid)) return; }
}
void set_cores(int tid, int mask)
{
    if (mask <= 0) mask = 0xFFFF;
    cpu_set_t set;
    CPU_ZERO(&set);
    for (int c = 0; c < 32; c++)
        if (mask & (1 << c)) CPU_SET(c, &set);
    sched_setaffinity(tid, sizeof set, &set);
}
}

/* For comparing within one run (PS3RECOMP_VK_AB). 0: the calling thread on the fast cores
 * or the slow ones; 1: the frame's threads ahead of normal ones; 2: heavy audio on the
 * slow cores or anywhere. */
extern "C" void ps3_android_tune(int what, int on)
{
    if (default_little_affinity_mask() <= 0) return;
    if (what == 0) set_cores(0, on ? default_perf_affinity_mask() : default_little_affinity_mask());
    for (int i = 0; i < 4; ++i) {
        const int frame = g_frame_tids[i].load(), audio = g_heavy_audio_tids[i].load();
        if (what == 1 && frame) setpriority(PRIO_PROCESS, (id_t)frame, on ? -10 : 0);
        if (what == 2 && audio) set_cores(audio, on ? default_little_affinity_mask() : 0);
    }
}

extern "C" void ps3_android_thread_started(const char* name)
{
    char short_name[16];
    snprintf(short_name, sizeof short_name, "%s", name);
    pthread_setname_np(pthread_self(), short_name);
    const int tid = (int)gettid();
    const char* roles = getenv("PS3RECOMP_ANDROID_PERF_ROLES");
    if (!roles || !roles[0]) roles = "ppu ,video clock,rsx present,spu,audio mix";
    if (!role_matches(name, roles)) {
        fprintf(stderr, "[android-perf] tid=%d name=\"%s\" policy=none\n", tid, name);
        return;
    }
    const int bg_audio = is_audio_bg_thread(name);
    if (strcmp(name, "video clock") == 0 || strcmp(name, "ppu main") == 0 || strstr(name, "DRAW_THREAD"))
        remember(g_frame_tids, tid);
    if (strncmp(name, "spu ", 4) == 0 || strstr(name, "_cellsurMix")) remember(g_heavy_audio_tids, tid);
    /* Sound is produced one 5.33 ms block at a time. At normal priority these threads
     * queue behind the renderer for a core and deliver blocks late, which is heard as
     * gaps. An app may lower the nice value of its own threads (Android's audio levels
     * are -16 and -19). PS3RECOMP_AUDIO_PRIORITY=0 leaves them alone. */
    if (env_int("PS3RECOMP_AUDIO_PRIORITY", 1)) {
        const int nice = strcmp(name, "audio mix") == 0 ? -19 : bg_audio ? -16 : 0;
        if (nice && setpriority(PRIO_PROCESS, (id_t)tid, nice) != 0)
            fprintf(stderr, "[android-perf] tid=%d name=\"%s\" audio priority refused (%d)\n", tid, name, errno);
    }
    const int clamp = env_int("PS3RECOMP_ANDROID_UCLAMP_MIN", 0);
    if (name && (strcmp(name, "video clock") == 0 ||
                 strcmp(name, "ppu main") == 0 ||
                 strstr(name, "DRAW_THREAD") != nullptr ||
                 strstr(name, "gameContent") != nullptr))
        adpf_add_thread((int32_t)tid);
    int clamp_rc = 0, clamp_err = 0;
    if (clamp > 0) {
        SchedAttr attr{};
        attr.size = sizeof attr;
        attr.sched_flags = kSchedKeepPolicy | kSchedKeepParams | kSchedUtilClampMin;
        attr.sched_util_min = (uint32_t)(clamp > 1024 ? 1024 : clamp);
        clamp_rc = (int)syscall(__NR_sched_setattr, 0, &attr, 0u);
        clamp_err = clamp_rc ? errno : 0;
    }
    const char* aff_env = getenv("PS3RECOMP_ANDROID_AFFINITY");
    int mask = (aff_env && aff_env[0]) ? (int)strtol(aff_env, nullptr, 16) : default_perf_affinity_mask();
    if (!(aff_env && aff_env[0]) && is_audio_bg_thread(name)) {
        /* Let SPU / CRI background threads float across all cores so they never
         * starve the 4 big cores nor stall on slow in-order little cores. */
        if (default_little_affinity_mask() > 0) mask = 0;
    }
    /* The threads that build a frame stay on the fast cores, and the audio ones run before
     * them there: the draw thread was found waiting for a core 20% of the time while the
     * slow cores had room. Bit 1 keeps the small audio helpers on the slow cores. Bit 2
     * puts the RSX walker there too, which only fits where they are the same design as the
     * fast ones. The SPU and the surround mixer float: held on slow cores they miss their
     * 5.33 ms blocks. PS3RECOMP_CORE_PLAN overrides (0: none). */
    if (!(aff_env && aff_env[0]) && default_little_affinity_mask() > 0) {
        const int plan = env_int("PS3RECOMP_CORE_PLAN", cores_share_design() ? 3 : 1);
        const bool heavy_audio = strncmp(name, "spu ", 4) == 0 || strstr(name, "_cellsurMix") != nullptr;
        if (((plan & 1) && is_audio_bg_thread(name) && !heavy_audio) || ((plan & 2) && strcmp(name, "video clock") == 0) ||
            ((plan & 4) && heavy_audio))
            mask = default_little_affinity_mask();
    }
    int aff_rc = 0, aff_err = 0;
    if (mask > 0) {
        cpu_set_t set;
        CPU_ZERO(&set);
        for (int c = 0; c < 32; c++)
            if (mask & (1 << c)) CPU_SET(c, &set);
        aff_rc = sched_setaffinity(0, sizeof set, &set);
        aff_err = aff_rc ? errno : 0;
    }
    fprintf(stderr, "[android-perf] tid=%d name=\"%s\" uclamp_min=%d rc=%d/%d affinity=0x%x rc=%d/%d\n",
            tid, name, clamp, clamp_rc, clamp_err, mask, aff_rc, aff_err);
}

namespace {
/* buttons | x << 16 | y << 24: one word, so that the game never reads half of a change. */
std::atomic<uint32_t> g_touch{128u << 16 | 128u << 24};
press_latch g_touch_presses = PRESS_LATCH_INIT;

uint64_t pad_clock_ms()     /* the clock of cellPad.c */
{
    timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000u + (uint64_t)now.tv_nsec / 1000000u;
}
}

extern "C" void ps3_touch_pad_state(uint16_t* buttons, uint8_t* lx, uint8_t* ly, int* active)
{
    const uint32_t now = g_touch.load(std::memory_order_relaxed), bits = press_latch_get(&g_touch_presses, pad_clock_ms());
    const uint8_t x = (uint8_t)(now >> 16), y = (uint8_t)(now >> 24);
    if (buttons) *buttons = (uint16_t)bits;
    if (lx) *lx = x;
    if (ly) *ly = y;
    if (active) *active = (bits != 0 || x != 128 || y != 128) ? 1 : 0;
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativeSetCutout(JNIEnv*, jclass, jint left, jint right)
{
    ultrawide_set_cutout(left, right);
}

/* The game's menu, a window of the system's, is over the game: a running stage is paused and
 * the buttons are the menu's. */
extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativeMenuOpen(JNIEnv*, jclass, jint state)
{
    quick_menu_hold(state);
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_PerfOverlay_nativeToggle(JNIEnv*, jclass)
{
    perf_overlay_toggle();
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_sonic4recomp_PerfOverlay_nativeVisible(JNIEnv*, jclass)
{
    return perf_overlay_visible() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_sonic4recomp_PerfOverlay_nativeGestureOn(JNIEnv*, jclass)
{
    return perf_overlay_gesture() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_PerfOverlay_nativeSetInsets(JNIEnv*, jclass, jint left, jint right, jint topLeft, jint topRight)
{
    perf_overlay_set_insets(left, right, topLeft, topRight);
}

/* Copies the panel into `pixels` when it is newer than `shown`. Returns its version, 0 for
 * "keep the last one", -1 when `pixels` is too small. place: x, y, w, h, output w, output h. */
extern "C" JNIEXPORT jint JNICALL
Java_com_sonic4recomp_PerfOverlay_nativePicture(JNIEnv* env, jclass, jobject pixels, jint shown, jintArray place)
{
    perf_picture p;
    if (!perf_overlay_acquire(0, 0, &p)) return 0;
    jint result = 0;
    if ((jint)p.version != shown) {
        const jlong need = (jlong)p.w * p.h * 4;
        const jint at[6] = { p.x, p.y, p.w, p.h, p.out_w, p.out_h };
        void* to = pixels ? env->GetDirectBufferAddress(pixels) : nullptr;
        env->SetIntArrayRegion(place, 0, 6, at);
        if (!to || env->GetDirectBufferCapacity(pixels) < need) {
            result = -1;
        } else {
            memcpy(to, p.rgba, (size_t)need);
            result = (jint)p.version;
        }
    }
    perf_overlay_release();
    return result;
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_PerfOverlay_nativeSetBattery(JNIEnv*, jclass, jfloat celsius)
{
    perf_overlay_set_battery(celsius);
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativeSetPowerSave(JNIEnv*, jclass, jboolean on)
{
    auto_gfx_set_power_save(on);
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativeSetPad(JNIEnv*, jclass, jint buttons, jint lx, jint ly)
{
    unsigned x = (unsigned)lx, y = (unsigned)ly;
    if (x > 255u) x = 255u;
    if (y > 255u) y = 255u;
    g_touch.store(((uint32_t)buttons & 0xFFFFu) | x << 16 | y << 24, std::memory_order_relaxed);
    const uint64_t ms = pad_clock_ms();
    press_latch_set(&g_touch_presses, (uint32_t)buttons & 0xFFFFu, ms);
    glyph_input(GSRC_TOUCH, (uint32_t)buttons & 0xFFFFu, x != 128u || y != 128u, ms);
}

/* Motion controls: MotionSensors.java, always on its own thread. */
extern "C" JNIEXPORT jboolean JNICALL
Java_com_sonic4recomp_MotionSensors_nativeWanted(JNIEnv*, jclass)
{
    return motion_wanted() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_MotionSensors_nativeSource(JNIEnv*, jclass, jint source)
{
    motion_source((uint32_t)source);
}

extern "C" JNIEXPORT void JNICALL
Java_com_sonic4recomp_MotionSensors_nativeSample(JNIEnv*, jclass, jint source, jint rotation,
    jfloat ax, jfloat ay, jfloat az, jboolean has_gyro, jfloat gx, jfloat gy, jfloat gz)
{
    constexpr float G = 9.80665f, DEGREES = 57.29578f;
    const float a[3] = { ax / G, ay / G, az / G }, w[3] = { gx * DEGREES, gy * DEGREES, gz * DEGREES };
    motion_sample s = {};
    s.time_ns = motion_now();
    s.source = (uint32_t)source;
    s.flags = MOTION_ACCEL | (has_gyro ? MOTION_GYRO : 0);
    if (rotation >= 0) {                        /* the phone itself */
        s.flags |= MOTION_ANY_PITCH | MOTION_SCREEN;
        motion_from_screen(rotation, a, s.accel);
        motion_from_screen(rotation, w, s.gyro);
    } else {                                    /* a controller: Android has its axes as the kernel, the shared ones */
        memcpy(s.accel, a, sizeof a);
        memcpy(s.gyro, w, sizeof w);
    }
    motion_publish(&s);
}

/* Vibration of a controller (cellPad.c): the activity finds it by vendor and product. */
static jmethodID activity_method(JNIEnv** env, jobject* activity, const char* name, const char* signature)
{
    *env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    *activity = *env ? static_cast<jobject>(SDL_AndroidGetActivity()) : nullptr;
    if (!*activity) return nullptr;
    jclass type = (*env)->GetObjectClass(*activity);
    jmethodID method = (*env)->GetMethodID(type, name, signature);
    if ((*env)->ExceptionCheck()) { (*env)->ExceptionClear(); method = nullptr; }
    (*env)->DeleteLocalRef(type);
    return method;
}
extern "C" int ps3_android_pad_has_rumble(int vid, int pid)
{
    JNIEnv* env;
    jobject activity;
    jmethodID method = activity_method(&env, &activity, "controllerHasRumble", "(II)Z");
    const int yes = method && env->CallBooleanMethod(activity, method, vid, pid);
    if (env && env->ExceptionCheck()) env->ExceptionClear();
    if (activity) env->DeleteLocalRef(activity);
    return yes;
}
extern "C" int ps3_android_pad_rumble(int vid, int pid, int low, int high, int ms)
{
    JNIEnv* env;
    jobject activity;
    jmethodID method = activity_method(&env, &activity, "controllerRumble", "(IIIII)V");
    if (method) env->CallVoidMethod(activity, method, vid, pid, low, high, ms);
    if (env && env->ExceptionCheck()) env->ExceptionClear();
    if (activity) env->DeleteLocalRef(activity);
    return method ? 0 : -1;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativeButtonLook(JNIEnv*, jclass)
{
    const int source = glyph_source();
    int style, touch;
    glyph_get_prefs(&style, &touch);
    if (source == GSRC_KEYBOARD) return -1;     /* before glyph_init: nothing is known yet */
    return touch * 2 + (source < GSRC_PADS ? 1 : 0);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativeShouldersWanted(JNIEnv*, jclass)
{
    return glyph_shoulders_wanted() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_sonic4recomp_Sonic4Activity_nativePadHeld(JNIEnv*, jclass)
{
    int stick;
    const uint32_t held = glyph_pads_held(&stick) & 0xFFFFu;
    return (jint)(held | (stick ? 1u << 16 : 0u));      /* TouchVisibility.STICK */
}
