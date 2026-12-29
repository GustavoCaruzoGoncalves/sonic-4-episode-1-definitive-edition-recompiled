/* Identification, the active source, the preference. See glyphs.h. */
#include "glyphs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
__declspec(dllimport) unsigned long long __stdcall GetTickCount64(void);
#endif
#if defined(_MSC_VER) && !defined(__clang__)   /* the launcher built with Microsoft's compiler */
#include <intrin.h>
#define __ATOMIC_RELAXED 0
#define __ATOMIC_ACQUIRE 2
#define __ATOMIC_RELEASE 3
#define __atomic_test_and_set(p, order) _InterlockedExchange8((volatile char*)(p), 1)
#define __atomic_clear(p, order)        ((void)_InterlockedExchange8((volatile char*)(p), 0))
/* x64 keeps the order of aligned accesses by itself; only the compiler has to be told. */
#define __atomic_load_n(p, order)       (_ReadWriteBarrier(), *(p))
#define __atomic_store_n(p, v, order)   (_ReadWriteBarrier(), (void)(*(p) = (v)), _ReadWriteBarrier())
#endif

static const char* const style_names[GSTYLE_COUNT] = {
    "auto", "switch", "xbox360", "xboxone", "xboxseries", "xbox", "ps3", "ps4", "ps5", "playstation", "generic", "letters",
};
static const uint8_t style_set[GSTYLE_COUNT] = {
    GSET_GENERIC, GSET_SWITCH, GSET_XBOX360, GSET_XBOXONE, GSET_XBOXSERIES, GSET_XBOX, GSET_PS3, GSET_PS4, GSET_PS5,
    GSET_PLAYSTATION, GSET_GENERIC, GSET_LETTERS,
};
static const char* const touch_names[GTOUCH_COUNT] = { "classic", "nintendo", "xbox", "playstation", "generic" };
/* The PlayStation touch buttons are the white ones of the DualSense. */
static const uint8_t touch_set[GTOUCH_COUNT] = { GSET_TOUCH, GSET_SWITCH, GSET_XBOX, GSET_PS5, GSET_GENERIC };
static const uint8_t set_body[GSET_COUNT] = {
    GBODY_PHONE, GBODY_PRO, GBODY_PRO, GBODY_XBOX, GBODY_XBOX, GBODY_XBOX, GBODY_XBOX, GBODY_PS, GBODY_PS, GBODY_PS,
    GBODY_PS, GBODY_XBOX, GBODY_XBOX, GBODY_KEYBOARD,
};

const char* glyph_style_name(int s) { return s >= 0 && s < GSTYLE_COUNT ? style_names[s] : style_names[0]; }
const char* glyph_touch_name(int t) { return t >= 0 && t < GTOUCH_COUNT ? touch_names[t] : touch_names[0]; }
static int find(const char* const* names, int n, const char* name)
{
    for (int i = 0; name && i < n; i++)
        if (!strcmp(names[i], name)) return i;
    return 0;
}
int glyph_style_from_name(const char* n) { return find(style_names, GSTYLE_COUNT, n); }
int glyph_touch_from_name(const char* n) { return find(touch_names, GTOUCH_COUNT, n); }

/* ---- identification ---- */
typedef struct { uint16_t vid, pid; uint8_t set; } device;
static const device devices[] = {
#include "glyph_devices.inc"
};

int glyph_set_for_device(uint16_t vid, uint16_t pid, int sdl_type)
{
    int lo = 0, hi = (int)(sizeof devices / sizeof devices[0]);
    const uint32_t id = (uint32_t)vid << 16 | pid;
    while (lo < hi) {
        const int mid = (lo + hi) / 2;
        const uint32_t at = (uint32_t)devices[mid].vid << 16 | devices[mid].pid;
        if (at == id) return devices[mid].set;
        if (at < id) lo = mid + 1; else hi = mid;
    }
    switch (sdl_type) {                         /* SDL_GameControllerType, SDL 2.30 */
    case 1:  return GSET_XBOX360;
    case 2:  return GSET_XBOX;                  /* SDL has one type for One and Series */
    case 3:  return GSET_PS3;
    case 4:  return GSET_PS4;
    case 5:  return GSET_SWITCH;
    case 7:  return GSET_PS5;
    case 11: case 12: case 13: return GSET_JOYCON;
    default: break;
    }
    switch (vid) {                              /* the maker, for a model newer than the table */
    case 0x045E: return GSET_XBOX;
    case 0x054C: return GSET_PLAYSTATION;
    case 0x057E: return GSET_SWITCH;
    case 0x28DE: return GSET_LETTERS;           /* Valve: A B X Y without colours */
    default:     return GSET_GENERIC;
    }
}

/* ---- state ---- */
/* How long the source in use must be quiet before another one takes over. Someone who touches
 * the screen while holding a stick keeps the icons they had; someone who puts one thing down and
 * picks another up never notices the wait. */
#define SWITCH_AFTER_MS 400
/* A button or a stick that has not changed for this long no longer counts as use: one that is stuck
 * or drifting would keep the icons, and the game, for good. */
#define STILL_AFTER_MS  5000
#define CONF_EVERY_MS   500

static struct {
    char conf[1024];
    long long conf_stamp;
    uint64_t conf_next;
    int style, touch, idle;
    int source;
    struct { uint8_t connected, set; uint32_t held; int stick; uint64_t used, changed; } src[GSRC_COUNT];
    int remapped, body;
    glyph_map map;
    glyph_view view;
    uint32_t epoch;
} s = { .idle = GSRC_KEYBOARD, .source = GSRC_KEYBOARD, .body = -1 };

static volatile char s_lock;
static void lock(void)   { while (__atomic_test_and_set(&s_lock, __ATOMIC_ACQUIRE)) { } }
static void unlock(void) { __atomic_clear(&s_lock, __ATOMIC_RELEASE); }

static void plain_map(glyph_map m)
{
    memset(m, GLYPH_NONE, sizeof(glyph_map));
    for (int g = 0; g < GLYPH_COUNT; g++) m[g][0] = (uint8_t)g;
}

void glyph_view_of_set(int set, glyph_view* v)
{
    memset(v, 0, sizeof *v);
    v->set = set >= 0 && set < GSET_COUNT ? set : GSET_GENERIC;
    v->body = set_body[v->set];
    plain_map(v->map);
}

static void resolve(void)
{
    glyph_view v;
    int set;
    if (s.source == GSRC_TOUCH) set = touch_set[s.touch];
    else if (s.style != GSTYLE_AUTO) {
        set = style_set[s.style];
        /* The Nintendo style on a Joy-Con keeps its separate arrow buttons. */
        if (set == GSET_SWITCH && s.source < GSRC_PADS && s.src[s.source].set == GSET_JOYCON) set = GSET_JOYCON;
    } else set = s.source == GSRC_KEYBOARD ? GSET_KEYBOARD : s.src[s.source].set;
    glyph_view_of_set(set, &v);
    v.source = s.source;
    if (s.source == GSRC_TOUCH) v.body = GBODY_PHONE;
    if (s.source < GSRC_PADS && s.remapped) {
        memcpy(v.map, s.map, sizeof v.map);
        v.remapped = 1;
        if (s.body >= 0) v.body = s.body;
    }
    /* The source alone changes no picture. */
    if (s.epoch && v.set == s.view.set && v.body == s.view.body && !memcmp(v.map, s.view.map, sizeof v.map)) {
        s.view.source = v.source;
        return;
    }
    s.view = v;
    __atomic_store_n(&s.epoch, s.epoch + 1 ? s.epoch + 1 : 1, __ATOMIC_RELEASE);
}

static void conf_read(void)
{
    struct stat st;
    if (!s.conf[0]) return;
    /* Written whole and renamed over, so the size and time are enough to see a new one. */
    const long long stamp = stat(s.conf, &st) ? -1 : (long long)st.st_mtime * 1000003 + (long long)st.st_size + (long long)st.st_ino * 7;
    if (stamp == s.conf_stamp) return;
    s.conf_stamp = stamp;
    int style = GSTYLE_AUTO, touch = GTOUCH_CLASSIC;
    FILE* f = stamp == -1 ? NULL : fopen(s.conf, "r");
    if (f) {
        char line[128], value[64];
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "style=%63s", value) == 1) style = glyph_style_from_name(value);
            else if (sscanf(line, "touch=%63s", value) == 1) touch = glyph_touch_from_name(value);
        }
        fclose(f);
    }
    s.style = style;
    s.touch = touch;
}

void glyph_init(const char* conf, int idle_source)
{
    lock();
    snprintf(s.conf, sizeof s.conf, "%s", conf ? conf : "");
    s.conf_stamp = 0;
    s.idle = s.source = idle_source == GSRC_TOUCH ? GSRC_TOUCH : GSRC_KEYBOARD;
    for (int i = 0; i < GSRC_COUNT; i++) {
        memset(&s.src[i], 0, sizeof s.src[i]);
        s.src[i].connected = i >= GSRC_PADS;
    }
    conf_read();
    resolve();
    unlock();
}

void glyph_pad_connected(int port, int set, uint64_t now)
{
    if (port < 0 || port >= GSRC_PADS || set < 0 || set >= GSET_COUNT) return;
    lock();
    s.src[port].connected = 1;
    s.src[port].set = (uint8_t)set;
    s.src[port].held = 0;
    s.src[port].stick = 0;
    s.src[port].changed = now;
    /* Plugging one in is choosing it, unless another controller is being used. */
    if (s.source >= GSRC_PADS || !s.src[s.source].connected) {
        s.source = port;
        s.src[port].used = now;
    }
    resolve();
    unlock();
}

void glyph_pad_gone(int port)
{
    if (port < 0 || port >= GSRC_PADS) return;
    lock();
    const int was = s.src[port].connected;
    s.src[port].connected = 0;
    if (was && s.source == port) {
        s.source = s.idle;
        uint64_t best = 0;
        for (int i = 0; i < GSRC_PADS; i++)
            if (s.src[i].connected && s.src[i].used >= best) { best = s.src[i].used; s.source = i; }
        resolve();
    }
    unlock();
}

void glyph_input(int source, uint32_t held, int stick, uint64_t now)
{
    if (source < 0 || source >= GSRC_COUNT) return;
    lock();
    /* A new press, or a stick leaving its centre. A button that is merely still down keeps the
     * source in use but does not take over: a stuck trigger must not win. */
    const int fresh = (held & ~s.src[source].held) || (stick && !s.src[source].stick);
    if (held != s.src[source].held || !stick != !s.src[source].stick) s.src[source].changed = now;
    s.src[source].held = held;
    s.src[source].stick = stick;
    if (s.src[source].connected && (held || stick) && now < s.src[source].changed + STILL_AFTER_MS) {
        const uint64_t last = s.src[s.source].used;
        if (source == s.source) s.src[source].used = now;
        else if (fresh && (!last || now >= last + SWITCH_AFTER_MS || !s.src[s.source].connected)) {
            s.source = source;
            s.src[source].used = now;
            resolve();
        }
    }
    unlock();
}

void glyph_tick(uint64_t now)
{
    if (!s.conf[0] || now < __atomic_load_n(&s.conf_next, __ATOMIC_RELAXED)) return;
    __atomic_store_n(&s.conf_next, now + CONF_EVERY_MS, __ATOMIC_RELAXED);
    lock();
    conf_read();
    resolve();
    unlock();
}

void glyph_conf_changed(void)
{
    lock();
    s.conf_stamp = 0;       /* the size, and on some cards the time, can be the ones it had */
    conf_read();
    resolve();
    unlock();
}

uint32_t glyph_pads_held(int* stick)
{
    uint32_t held = 0;
    int moved = 0;
    lock();
    for (int i = 0; i < GSRC_PADS; i++)
        if (s.src[i].connected) { held |= s.src[i].held; moved |= s.src[i].stick; }
    unlock();
    if (stick) *stick = moved != 0;
    return held;
}

/* The renderer's thread writes, the one that reads the touchscreen asks. */
static uint32_t s_shoulders_ms;
static uint32_t clock_ms(void)          /* never 0; wraps, which the difference survives */
{
#ifdef _WIN32
    return (uint32_t)GetTickCount64() | 1u;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)((uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u) | 1u;
#endif
}
void glyph_shoulders_shown(void) { __atomic_store_n(&s_shoulders_ms, clock_ms(), __ATOMIC_RELAXED); }
int glyph_shoulders_wanted(void)
{
    const uint32_t at = __atomic_load_n(&s_shoulders_ms, __ATOMIC_RELAXED);
    return at && clock_ms() - at + 1u < 500u;
}

int glyph_source(void) { lock(); const int v = s.source; unlock(); return v; }

void glyph_get_prefs(int* style, int* touch)
{
    lock();
    if (style) *style = s.style;
    if (touch) *touch = s.touch;
    unlock();
}

void glyph_set_prefs(int style, int touch, int save)
{
    char conf[sizeof s.conf], tmp[sizeof s.conf + 8];
    lock();
    s.style = style >= 0 && style < GSTYLE_COUNT ? style : GSTYLE_AUTO;
    s.touch = touch >= 0 && touch < GTOUCH_COUNT ? touch : GTOUCH_CLASSIC;
    style = s.style;
    touch = s.touch;
    memcpy(conf, s.conf, sizeof conf);
    resolve();
    unlock();
    if (!save || !conf[0]) return;
    snprintf(tmp, sizeof tmp, "%s.new", conf);
    FILE* f = fopen(tmp, "w");
    if (!f) return;
    fprintf(f, "# Controller icons: docs/CONTROLLER_VISUAL_SYSTEM\nstyle=%s\ntouch=%s\n", style_names[style], touch_names[touch]);
    if (fclose(f)) { remove(tmp); return; }
#if defined(_WIN32) || defined(__SWITCH__)
    remove(conf);                               /* rename does not replace there */
#endif
    rename(tmp, conf);
}

void glyph_set_map(const glyph_map* map, int body)
{
    lock();
    s.remapped = map != NULL;
    s.body = map ? body : -1;
    if (map) memcpy(s.map, *map, sizeof s.map);
    resolve();
    unlock();
}

uint32_t glyph_epoch(void)
{
    const uint32_t e = __atomic_load_n(&s.epoch, __ATOMIC_ACQUIRE);
    if (e) return e;
    lock();
    if (!s.epoch) resolve();
    unlock();
    return __atomic_load_n(&s.epoch, __ATOMIC_ACQUIRE);
}

void glyph_current(glyph_view* out)
{
    glyph_epoch();
    lock();
    *out = s.view;
    unlock();
}
