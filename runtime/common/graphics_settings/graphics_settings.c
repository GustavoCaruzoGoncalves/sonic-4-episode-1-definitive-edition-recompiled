#include "graphics_settings.h"
#include "../frame_timing/frame_clock.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char* const kName[GFX_LIVE_COUNT] = {
    "PS3RECOMP_VK_ANISO", "PS3RECOMP_VK_OUTPUT_FILTER", "RSX_VK_SYNC",
    "VK_DRAW_BATCH_FULL_BARRIER", "PS3RECOMP_VK_SHADER_QUALITY", "RSX_VK_PRESENT_MODE",
    "PS3RECOMP_VK_FPS", "PS3RECOMP_FPS_LIMIT", "PS3_FRAME_WAIT",
};
#define GFX_UNREAD (-1000)
static int  s_value[GFX_LIVE_COUNT] = { GFX_UNREAD, GFX_UNREAD, GFX_UNREAD, GFX_UNREAD, GFX_UNREAD,
                                        GFX_UNREAD, GFX_UNREAD, GFX_UNREAD, GFX_UNREAD };
static int  s_seen[GFX_LIVE_COUNT];     /* what the renderer was told; valid once s_value is read */
static char s_file[4096];       /* what the last look at the file found */
static long long s_next_ms;

int gfx_parse(int option, const char* t)
{
    const int given = t && *t;
    switch (option) {
    case GFX_ANISO: {
        const int n = given ? atoi(t) : 0;
        return n < 2 ? 0 : n > 16 ? 16 : n;
    }
    case GFX_NEAREST:      return given && (*t == 'n' || *t == 'N');
    case GFX_GPU_SYNC:     return given && *t != '0';
    case GFX_FULL_BARRIER: return given ? *t != '0' : -1;
    case GFX_QUALITY:
        if (!given) return GFX_QUALITY_AUTO;
        if (!strcmp(t, "low")   || !strcmp(t, "1")) return GFX_QUALITY_LOW;
        if (!strcmp(t, "high")  || !strcmp(t, "2")) return GFX_QUALITY_HIGH;
        if (!strcmp(t, "ultra") || !strcmp(t, "3")) return GFX_QUALITY_ULTRA;
        return GFX_QUALITY_AUTO;
    case GFX_PRESENT_MODE:
        if (given && (*t == 'm' || *t == 'M')) return GFX_PRESENT_MAILBOX;
        if (given && (*t == 'i' || *t == 'I')) return GFX_PRESENT_IMMEDIATE;
        return GFX_PRESENT_FIFO;
    case GFX_FPS_LOG:      return given && !strcmp(t, "1");
    case GFX_FPS_LIMIT:    return (int)frame_clock_parse_fps(t);
    case GFX_FRAME_WAIT: {
        if (given && !strcmp(t, "coarse")) return -1;
        const int n = given ? atoi(t) : 0;
        return n < 0 ? 0 : n > 100 ? 100 : n;
    }
    }
    return 0;
}

/* The value `name` has in the file, copied to `out`; 0 when it has none. */
static int in_file(const char* name, char* out, size_t cap)
{
    const size_t n = strlen(name);
    int found = 0;
    for (const char* l = s_file; *l; ) {
        const char* e = strchr(l, '\n');
        size_t len = e ? (size_t)(e - l) : strlen(l);
        if (len > n && !strncmp(l, name, n) && l[n] == '=') {
            size_t v = len - n - 1;
            if (v && l[n + v] == '\r') v--;
            if (v >= cap) v = cap - 1;
            memcpy(out, l + n + 1, v);
            out[v] = 0;
            found = 1;                      /* the last line wins */
        }
        l += len + (e ? 1 : 0);
    }
    return found;
}

static void read_file(void)
{
    const char* path = getenv("PS3RECOMP_GRAPHICS_CONFIG");
    FILE* f = path && *path ? fopen(path, "rb") : NULL;
    if (!f) return;                         /* being replaced: keep what is known */
    const size_t n = fread(s_file, 1, sizeof s_file - 1, f);
    s_file[n] = 0;
    fclose(f);
}

static int current(int option)
{
    char text[64];
    return gfx_parse(option, in_file(kName[option], text, sizeof text) ? text : getenv(kName[option]));
}

int gfx_live(int option)
{
    if (option < 0 || option >= GFX_LIVE_COUNT) return 0;
    int v = __atomic_load_n(&s_value[option], __ATOMIC_RELAXED);
    if (v != GFX_UNREAD) return v;
    v = gfx_parse(option, getenv(kName[option]));       /* the file joins at the first poll */
    int unread = GFX_UNREAD;
    __atomic_store_n(&s_seen[option], v, __ATOMIC_RELAXED);
    if (!__atomic_compare_exchange_n(&s_value[option], &unread, v, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED))
        return unread;                                  /* another thread was first */
    return v;
}

static long long now_ms(void)
{
    struct timespec t;
#ifdef _WIN32
    timespec_get(&t, TIME_UTC);
#else
    clock_gettime(CLOCK_MONOTONIC, &t);
#endif
    return (long long)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

void gfx_live_reload(void) { s_next_ms = 0; }

unsigned gfx_live_poll(void)
{
    static int have = -1;
    if (have < 0) { const char* p = getenv("PS3RECOMP_GRAPHICS_CONFIG"); have = p && *p; }
    if (!have) {
        const char* p = getenv("PS3RECOMP_GRAPHICS_CONFIG");
        have = p && *p;
        if (!have) return 0;
    }
    const long long now = now_ms();
    if (now < s_next_ms && s_next_ms - now <= 500) return 0;
    s_next_ms = now + 500;
    read_file();
    unsigned changed = 0;
    for (int i = 0; i < GFX_LIVE_COUNT; i++) {
        const int old = gfx_live(i), v = current(i);
        if (v == old) continue;
        __atomic_store_n(&s_value[i], v, __ATOMIC_RELAXED);
        changed |= 1u << i;
        fprintf(stderr, "[graphics] live %s: %d -> %d\n", kName[i], old, v);
    }
    if (changed & (1u << GFX_FPS_LIMIT)) frame_clock_set_present_fps((unsigned)gfx_live(GFX_FPS_LIMIT));
    return changed;
}

unsigned gfx_live_changes(void)
{
    unsigned changed = 0;
    for (int i = 0; i < GFX_LIVE_COUNT; i++) {
        const int v = gfx_live(i);
        if (v == __atomic_load_n(&s_seen[i], __ATOMIC_RELAXED)) continue;
        __atomic_store_n(&s_seen[i], v, __ATOMIC_RELAXED);
        changed |= 1u << i;
    }
    return changed;
}

void gfx_reset(void)
{
    for (int i = 0; i < GFX_LIVE_COUNT; i++) s_value[i] = GFX_UNREAD;
    s_file[0] = 0;
    s_next_ms = 0;
}

int gfx_flag(const char* name)
{
    const char* e = getenv(name);
    return e && *e && strcmp(e, "0") != 0;
}

int gfx_msaa(void)
{
    const char* e = getenv("PS3RECOMP_VK_MSAA");
    const int n = e ? atoi(e) : 0;          /* "auto" and "off" are 1x, the game's own */
    return n >= 8 ? 8 : n >= 4 ? 4 : n >= 2 ? 2 : 1;
}

int gfx_shader_async(void)
{
    const char* e = getenv("PS3RECOMP_VK_SHADER_MODE");
    return e && (!strcmp(e, "async") || !strcmp(e, "async_mt") || !strcmp(e, "1"));
}

int gfx_shader_workers(int cpus)
{
    const char* e = getenv("PS3RECOMP_VK_SHADER_WORKERS");
    const int n = e ? atoi(e) : 0;
    if (n > 0) return n > GFX_MAX_WORKERS ? GFX_MAX_WORKERS : n;
    return cpus >= 8 ? 4 : cpus >= 4 ? 2 : 1;
}

int gfx_video_1080(void)
{
    const char* e = getenv("PS3_VIDEO_RES");
    if (e && *e && strcmp(e, "auto")) return !strcmp(e, "1080p") || !strcmp(e, "1080") || !strcmp(e, "1");
    const char* h = getenv("PS3RECOMP_VK_HEIGHT");
    if (!h || !*h) h = getenv("PS3RECOMP_GL_HEIGHT");
    return h && atoi(h) >= 1080;
}

const char* gfx_quality_name(int q)
{
    static const char* const names[] = { "auto", "low", "high", "ultra" };
    return q >= 0 && q < 4 ? names[q] : "auto";
}

void gfx_report(const char* option, int requested, int applied, const char* reason)
{
    fprintf(stderr, "[graphics] option=%s requested=%d applied=%d reason=%s\n",
            option, requested, applied, reason && *reason ? reason : "ok");
}
