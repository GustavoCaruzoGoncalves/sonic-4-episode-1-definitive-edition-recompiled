/* In-game trophy notification. Software-rasterized so Vulkan and
 * OpenGL can composite the same RGBA image at present time. */

#include "trophy_overlay.h"
#include "sceNpTrophy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
static CRITICAL_SECTION g_lock;
static volatile LONG g_lock_init;
static void overlay_lock(void)
{
    if (InterlockedCompareExchange(&g_lock_init, 1, 0) == 0) {
        InitializeCriticalSection(&g_lock);
        InterlockedExchange(&g_lock_init, 2);
    } else {
        while (g_lock_init != 2) Sleep(0);
    }
    EnterCriticalSection(&g_lock);
}
static void overlay_unlock(void) { LeaveCriticalSection(&g_lock); }
#else
#include <pthread.h>
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static void overlay_lock(void) { pthread_mutex_lock(&g_lock); }
static void overlay_unlock(void) { pthread_mutex_unlock(&g_lock); }
#endif

enum { QUEUE_MAX = 16 };

typedef struct Queued {
    TrophyOverlayNotice notice;
    unsigned char* icon_copy;
} Queued;

static struct {
    int configured;
    int notify;
    int animations;
    int ingame;
    int sound;
    int duration_ms;
    Queued q[QUEUE_MAX];
    int head, count;
    double shown_at;
    int showing;
    unsigned char* icon_live;
} g;

static double now_sec(void)
{
#ifdef _WIN32
    return (double)GetTickCount64() / 1000.0;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
#endif
}

static int env_flag(const char* name, int fallback)
{
    const char* e = getenv(name);
    if (!e || !e[0]) return fallback;
    return e[0] != '0';
}

void trophy_overlay_configure_from_env(void)
{
    const char* ms;
    overlay_lock();
    g.notify = env_flag("SONIC4_TROPHY_NOTIFY", 1);
    g.animations = env_flag("SONIC4_TROPHY_ANIM", 1);
    g.ingame = env_flag("SONIC4_TROPHY_INGAME", 1);
    g.sound = env_flag("SONIC4_TROPHY_SOUND", 1);
    g.duration_ms = 4500;
    ms = getenv("SONIC4_TROPHY_NOTIFY_MS");
    if (ms && ms[0]) {
        int v = atoi(ms);
        if (v < 1500) v = 1500;
        if (v > 12000) v = 12000;
        g.duration_ms = v;
    }
    g.configured = 1;
    overlay_unlock();
}

/* Bounds-safe UTF-8 decoder returning Unicode scalar value. */
static unsigned int utf8_next(const char** pp)
{
    const unsigned char* p = (const unsigned char*)*pp;
    unsigned char b0 = p[0];
    if (b0 == 0) return 0;
    if (b0 < 0x80) {
        *pp += 1;
        return b0;
    }
    if ((b0 & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        unsigned int cp = ((unsigned int)(b0 & 0x1F) << 6) | (unsigned int)(p[1] & 0x3F);
        *pp += 2;
        return cp >= 0x80 ? cp : 0xFFFD;
    }
    if ((b0 & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        unsigned int cp = ((unsigned int)(b0 & 0x0F) << 12) |
                          ((unsigned int)(p[1] & 0x3F) << 6) |
                          (unsigned int)(p[2] & 0x3F);
        *pp += 3;
        return cp >= 0x800 ? cp : 0xFFFD;
    }
    if ((b0 & 0xF8) == 0xF0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80 && (p[3] & 0xC0) == 0x80) {
        unsigned int cp = ((unsigned int)(b0 & 0x07) << 18) |
                          ((unsigned int)(p[1] & 0x3F) << 12) |
                          ((unsigned int)(p[2] & 0x3F) << 6) |
                          (unsigned int)(p[3] & 0x3F);
        *pp += 4;
        return (cp >= 0x10000 && cp <= 0x10FFFF) ? cp : 0xFFFD;
    }
    *pp += 1;
    return 0xFFFD;
}

/* Polish and Turkish letters outside Latin-1: base glyph and accent mask. */
static const struct { unsigned short cp; char base; unsigned char accent; } LATIN_EXT[] = {
    {0x0104,'A',7},{0x0105,'a',7},{0x0106,'C',2},{0x0107,'c',2},{0x0118,'E',7},{0x0119,'e',7},
    {0x0141,'L',10},{0x0142,'l',10},{0x0143,'N',2},{0x0144,'n',2},{0x015A,'S',2},{0x015B,'s',2},
    {0x0179,'Z',2},{0x017A,'z',2},{0x017B,'Z',8},{0x017C,'z',8},
    {0x011E,'G',9},{0x011F,'g',9},{0x0130,'I',8},{0x0131,'i',11},{0x015E,'S',5},{0x015F,'s',5},
};

static int latin_ext_index(unsigned int cp)
{
    int i;
    for (i = 0; i < (int)(sizeof LATIN_EXT / sizeof LATIN_EXT[0]); i++)
        if (LATIN_EXT[i].cp == cp) return i;
    return -1;
}

static int has_non_latin_glyphs(const char* s)
{
    const char* p = s;
    unsigned int cp;
    if (!s) return 0;
    while ((cp = utf8_next(&p)) != 0) {
        if (cp <= 0xFF) continue;
        /* Common typographic punctuation we render directly */
        if (cp == 0x2013 || cp == 0x2014 || cp == 0x2018 || cp == 0x2019 ||
            cp == 0x201C || cp == 0x201D || cp == 0x2022 || cp == 0x2026)
            continue;
        if (latin_ext_index(cp) >= 0) continue;
        return 1;
    }
    return 0;
}

static void copy_utf8(char* dst, size_t cap, const char* src)
{
    size_t len;
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = 0; return; }
    len = strlen(src);
    if (len >= cap) {
        len = cap - 1;
        /* Avoid splitting a multi-byte UTF-8 sequence at the end. */
        while (len > 0 && ((unsigned char)src[len] & 0xC0) == 0x80)
            len--;
    }
    memcpy(dst, src, len);
    dst[len] = 0;
}

void trophy_overlay_enqueue(const TrophyOverlayNotice* notice)
{
    Queued* slot;
    size_t bytes;
    int qcount;
    char log_name[128];
    if (!notice) return;
    if (!g.configured) trophy_overlay_configure_from_env();
    overlay_lock();
    if ((!notice->message && (!g.notify || !g.ingame)) || g.count >= QUEUE_MAX) {
        overlay_unlock();
        return;
    }
    slot = &g.q[(g.head + g.count) % QUEUE_MAX];
    memset(slot, 0, sizeof *slot);
    slot->notice = *notice;
    copy_utf8(slot->notice.name, sizeof slot->notice.name, notice->name);
    copy_utf8(slot->notice.detail, sizeof slot->notice.detail, notice->detail);
    copy_utf8(slot->notice.name_en, sizeof slot->notice.name_en, notice->name_en);
    copy_utf8(slot->notice.detail_en, sizeof slot->notice.detail_en, notice->detail_en);
    if (notice->icon_rgba && notice->icon_w > 0 && notice->icon_h > 0) {
        bytes = (size_t)notice->icon_w * (size_t)notice->icon_h * 4u;
        slot->icon_copy = (unsigned char*)malloc(bytes);
        if (slot->icon_copy) {
            memcpy(slot->icon_copy, notice->icon_rgba, bytes);
            slot->notice.icon_rgba = slot->icon_copy;
        } else {
            slot->notice.icon_rgba = NULL;
        }
    } else {
        slot->notice.icon_rgba = NULL;
    }
    g.count++;
    qcount = g.count;
    copy_utf8(log_name, sizeof log_name, slot->notice.name);
    overlay_unlock();
    if (!notice->message) fprintf(stderr, "[trophy] queued notification for #%d (%s), queue=%d\n",
            notice->trophy_id, log_name, qcount);
    (void)g.sound;
}

int trophy_overlay_active(void)
{
    int active;
    if (!g.configured) trophy_overlay_configure_from_env();
    overlay_lock();
    active = g.showing || g.count > 0;
    overlay_unlock();
    return active;
}

/* 8x8 ASCII font bitmaps for U+0020..U+007E. */
static const unsigned char FONT8[96][8] = {
    {0,0,0,0,0,0,0,0},{0x18,0x18,0x18,0x18,0x18,0,0x18,0},{0x6C,0x6C,0x24,0,0,0,0,0},
    {0x6C,0x6C,0xFE,0x6C,0xFE,0x6C,0x6C,0},{0x18,0x3E,0x60,0x3C,0x06,0x7C,0x18,0},
    {0x62,0x66,0x0C,0x18,0x30,0x66,0x46,0},{0x38,0x6C,0x38,0x76,0xDC,0xCC,0x76,0},
    {0x18,0x18,0x10,0,0,0,0,0},{0x0C,0x18,0x30,0x30,0x30,0x18,0x0C,0},
    {0x30,0x18,0x0C,0x0C,0x0C,0x18,0x30,0},{0,0x66,0x3C,0xFF,0x3C,0x66,0,0},
    {0,0x18,0x18,0x7E,0x18,0x18,0,0},{0,0,0,0,0,0x18,0x18,0x10},
    {0,0,0,0x7E,0,0,0,0},{0,0,0,0,0,0x18,0x18,0},{0x06,0x0C,0x18,0x30,0x60,0xC0,0x80,0},
    {0x3C,0x66,0x6E,0x76,0x66,0x66,0x3C,0},{0x18,0x38,0x18,0x18,0x18,0x18,0x7E,0},
    {0x3C,0x66,0x06,0x0C,0x18,0x30,0x7E,0},{0x3C,0x66,0x06,0x1C,0x06,0x66,0x3C,0},
    {0x0C,0x1C,0x3C,0x6C,0x7E,0x0C,0x0C,0},{0x7E,0x60,0x7C,0x06,0x06,0x66,0x3C,0},
    {0x1C,0x30,0x60,0x7C,0x66,0x66,0x3C,0},{0x7E,0x06,0x0C,0x18,0x30,0x30,0x30,0},
    {0x3C,0x66,0x66,0x3C,0x66,0x66,0x3C,0},{0x3C,0x66,0x66,0x3E,0x06,0x0C,0x38,0},
    {0,0x18,0x18,0,0,0x18,0x18,0},{0,0x18,0x18,0,0,0x18,0x18,0x10},
    {0x0C,0x18,0x30,0x60,0x30,0x18,0x0C,0},{0,0,0x7E,0,0x7E,0,0,0},
    {0x30,0x18,0x0C,0x06,0x0C,0x18,0x30,0},{0x3C,0x66,0x06,0x0C,0x18,0,0x18,0},
    {0x3C,0x66,0x6E,0x6A,0x6E,0x60,0x3C,0},{0x18,0x3C,0x66,0x66,0x7E,0x66,0x66,0},
    {0x7C,0x66,0x66,0x7C,0x66,0x66,0x7C,0},{0x3C,0x66,0x60,0x60,0x60,0x66,0x3C,0},
    {0x78,0x6C,0x66,0x66,0x66,0x6C,0x78,0},{0x7E,0x60,0x60,0x7C,0x60,0x60,0x7E,0},
    {0x7E,0x60,0x60,0x7C,0x60,0x60,0x60,0},{0x3C,0x66,0x60,0x6E,0x66,0x66,0x3C,0},
    {0x66,0x66,0x66,0x7E,0x66,0x66,0x66,0},{0x7E,0x18,0x18,0x18,0x18,0x18,0x7E,0},
    {0x3E,0x0C,0x0C,0x0C,0x0C,0x6C,0x38,0},{0x66,0x6C,0x78,0x70,0x78,0x6C,0x66,0},
    {0x60,0x60,0x60,0x60,0x60,0x60,0x7E,0},{0x63,0x77,0x7F,0x6B,0x63,0x63,0x63,0},
    {0x66,0x76,0x7E,0x7E,0x6E,0x66,0x66,0},{0x3C,0x66,0x66,0x66,0x66,0x66,0x3C,0},
    {0x7C,0x66,0x66,0x7C,0x60,0x60,0x60,0},{0x3C,0x66,0x66,0x66,0x6A,0x6C,0x36,0},
    {0x7C,0x66,0x66,0x7C,0x78,0x6C,0x66,0},{0x3C,0x66,0x60,0x3C,0x06,0x66,0x3C,0},
    {0x7E,0x18,0x18,0x18,0x18,0x18,0x18,0},{0x66,0x66,0x66,0x66,0x66,0x66,0x3C,0},
    {0x66,0x66,0x66,0x66,0x66,0x3C,0x18,0},{0x63,0x63,0x63,0x6B,0x7F,0x77,0x63,0},
    {0x66,0x66,0x3C,0x18,0x3C,0x66,0x66,0},{0x66,0x66,0x66,0x3C,0x18,0x18,0x18,0},
    {0x7E,0x06,0x0C,0x18,0x30,0x60,0x7E,0},{0x3C,0x30,0x30,0x30,0x30,0x30,0x3C,0},
    {0x80,0xC0,0x60,0x30,0x18,0x0C,0x06,0},{0x3C,0x0C,0x0C,0x0C,0x0C,0x0C,0x3C,0},
    {0x18,0x3C,0x66,0,0,0,0,0},{0,0,0,0,0,0,0x7E,0},
    {0x18,0x18,0x08,0,0,0,0,0},{0,0,0x3C,0x06,0x3E,0x66,0x3E,0},
    {0x60,0x60,0x7C,0x66,0x66,0x66,0x7C,0},{0,0,0x3C,0x66,0x60,0x66,0x3C,0},
    {0x06,0x06,0x3E,0x66,0x66,0x66,0x3E,0},{0,0,0x3C,0x66,0x7E,0x60,0x3C,0},
    {0x1C,0x30,0x7C,0x30,0x30,0x30,0x30,0},{0,0,0x3E,0x66,0x66,0x3E,0x06,0x3C},
    {0x60,0x60,0x7C,0x66,0x66,0x66,0x66,0},{0x18,0,0x38,0x18,0x18,0x18,0x3C,0},
    {0x0C,0,0x1C,0x0C,0x0C,0x0C,0x6C,0x38},{0x60,0x60,0x66,0x6C,0x78,0x6C,0x66,0},
    {0x38,0x18,0x18,0x18,0x18,0x18,0x3C,0},{0,0,0x6C,0x7E,0x7E,0x6B,0x63,0},
    {0,0,0x7C,0x66,0x66,0x66,0x66,0},{0,0,0x3C,0x66,0x66,0x66,0x3C,0},
    {0,0,0x7C,0x66,0x66,0x7C,0x60,0x60},{0,0,0x3E,0x66,0x66,0x3E,0x06,0x06},
    {0,0,0x6C,0x76,0x60,0x60,0x60,0},{0,0,0x3E,0x60,0x3C,0x06,0x7C,0},
    {0x30,0x30,0x7C,0x30,0x30,0x30,0x1C,0},{0,0,0x66,0x66,0x66,0x66,0x3E,0},
    {0,0,0x66,0x66,0x66,0x3C,0x18,0},{0,0,0x63,0x6B,0x7F,0x7F,0x36,0},
    {0,0,0x66,0x3C,0x18,0x3C,0x66,0},{0,0,0x66,0x66,0x66,0x3E,0x06,0x3C},
    {0,0,0x7E,0x0C,0x18,0x30,0x7E,0},{0x0E,0x18,0x18,0x70,0x18,0x18,0x0E,0},
    {0x18,0x18,0x18,0x18,0x18,0x18,0x18,0},{0x70,0x18,0x18,0x0E,0x18,0x18,0x70,0},
    {0,0,0x32,0x7E,0x4C,0,0,0},{0,0,0,0,0,0,0,0}
};

/* Extra punctuation and diacritic masks composed with base ASCII glyphs. */
static const unsigned char GLYPH_MIDDOT[8]  = {0,0,0,0x18,0x18,0,0,0};
static const unsigned char GLYPH_BULLET[8]  = {0,0,0x18,0x3C,0x3C,0x18,0,0};
static const unsigned char GLYPH_INV_EXCL[8]= {0,0x18,0,0x18,0x18,0x18,0x18,0x18};
static const unsigned char GLYPH_INV_QUES[8]= {0,0x18,0,0x18,0x30,0x60,0x66,0x3C};
static const unsigned char GLYPH_SHARP_S[8] = {0x3C,0x66,0x66,0x6C,0x66,0x66,0x6C,0x60};
static const unsigned char GLYPH_EMDASH[8]  = {0,0,0,0xFF,0,0,0,0};
static const unsigned char GLYPH_ELLIPSIS[8]= {0,0,0,0,0,0,0xDB,0};

static void compose_accent(unsigned char out[8], char base, int accent)
{
    int r;
    const unsigned char* gbase = FONT8[(unsigned char)base - 32];
    int is_upper = (base >= 'A' && base <= 'Z');
    memcpy(out, gbase, 8);
    /* Shift body down 2 rows on uppercase so accents leave a clean 1px gap. */
    if (is_upper && accent != 5 && accent != 7 && accent != 10) {
        for (r = 7; r >= 2; r--) out[r] = out[r - 2];
        out[0] = 0;
        out[1] = 0;
    }
    switch (accent) {
    case 1: /* grave ` */
        out[0] |= is_upper ? 0x30 : 0x60;
        if (!is_upper) out[1] |= 0x30;
        break;
    case 2: /* acute ' */
        out[0] |= is_upper ? 0x0C : 0x06;
        if (!is_upper) out[1] |= 0x0C;
        break;
    case 3: /* circumflex ^ */
        out[0] |= 0x18;
        if (!is_upper) out[1] |= 0x24;
        break;
    case 4: /* tilde ~ */
        out[0] |= 0x34;
        if (!is_upper) out[1] |= 0x2C;
        break;
    case 5: /* cedilla , */
        out[7] |= 0x18;
        out[6] |= 0x0C;
        break;
    case 6: /* diaeresis .. */
        out[0] |= 0x24;
        break;
    case 7: /* ogonek */
        out[7] |= 0x0E;
        break;
    case 8: /* dot above */
        out[0] |= 0x18;
        break;
    case 9: /* breve */
        out[0] |= 0x24;
        if (!is_upper) out[1] |= 0x18;
        break;
    case 10: /* stroke through l */
        out[2] |= 0x04;
        out[3] |= is_upper ? 0x78 : 0x3C;
        out[4] |= is_upper ? 0xC0 : 0x20;
        break;
    case 11: /* dotless i */
        out[0] = 0;
        break;
    default:
        break;
    }
}

static void glyph_for_codepoint(unsigned int cp, unsigned char out[8])
{
    if (cp >= 32 && cp <= 126) {
        memcpy(out, FONT8[cp - 32], 8);
        return;
    }
    switch (cp) {
    /* Typographic punctuation & symbols (fixes "SONIC 4 · EPISODE I"!) */
    case 0x00A0: memset(out, 0, 8); return;
    case 0x00A1: memcpy(out, GLYPH_INV_EXCL, 8); return;
    case 0x00B7: memcpy(out, GLYPH_MIDDOT, 8); return;
    case 0x00BF: memcpy(out, GLYPH_INV_QUES, 8); return;
    case 0x2013:
    case 0x2014: memcpy(out, GLYPH_EMDASH, 8); return;
    case 0x2018:
    case 0x2019: memcpy(out, FONT8['\'' - 32], 8); return;
    case 0x201C:
    case 0x201D: memcpy(out, FONT8['"' - 32], 8); return;
    case 0x2022: memcpy(out, GLYPH_BULLET, 8); return;
    case 0x2026: memcpy(out, GLYPH_ELLIPSIS, 8); return;
    case 0x00DF: memcpy(out, GLYPH_SHARP_S, 8); return;
    /* Uppercase Latin-1 */
    case 0x00C0: compose_accent(out, 'A', 1); return;
    case 0x00C1: compose_accent(out, 'A', 2); return;
    case 0x00C2: compose_accent(out, 'A', 3); return;
    case 0x00C3: compose_accent(out, 'A', 4); return;
    case 0x00C4: compose_accent(out, 'A', 6); return;
    case 0x00C5: compose_accent(out, 'A', 3); return;
    case 0x00C7: compose_accent(out, 'C', 5); return;
    case 0x00C8: compose_accent(out, 'E', 1); return;
    case 0x00C9: compose_accent(out, 'E', 2); return;
    case 0x00CA: compose_accent(out, 'E', 3); return;
    case 0x00CB: compose_accent(out, 'E', 6); return;
    case 0x00CC: compose_accent(out, 'I', 1); return;
    case 0x00CD: compose_accent(out, 'I', 2); return;
    case 0x00CE: compose_accent(out, 'I', 3); return;
    case 0x00CF: compose_accent(out, 'I', 6); return;
    case 0x00D1: compose_accent(out, 'N', 4); return;
    case 0x00D2: compose_accent(out, 'O', 1); return;
    case 0x00D3: compose_accent(out, 'O', 2); return;
    case 0x00D4: compose_accent(out, 'O', 3); return;
    case 0x00D5: compose_accent(out, 'O', 4); return;
    case 0x00D6: compose_accent(out, 'O', 6); return;
    case 0x00D9: compose_accent(out, 'U', 1); return;
    case 0x00DA: compose_accent(out, 'U', 2); return;
    case 0x00DB: compose_accent(out, 'U', 3); return;
    case 0x00DC: compose_accent(out, 'U', 6); return;
    case 0x00DD: compose_accent(out, 'Y', 2); return;
    /* Lowercase Latin-1 */
    case 0x00E0: compose_accent(out, 'a', 1); return;
    case 0x00E1: compose_accent(out, 'a', 2); return;
    case 0x00E2: compose_accent(out, 'a', 3); return;
    case 0x00E3: compose_accent(out, 'a', 4); return;
    case 0x00E4: compose_accent(out, 'a', 6); return;
    case 0x00E5: compose_accent(out, 'a', 3); return;
    case 0x00E7: compose_accent(out, 'c', 5); return;
    case 0x00E8: compose_accent(out, 'e', 1); return;
    case 0x00E9: compose_accent(out, 'e', 2); return;
    case 0x00EA: compose_accent(out, 'e', 3); return;
    case 0x00EB: compose_accent(out, 'e', 6); return;
    case 0x00EC: compose_accent(out, 'i', 1); return;
    case 0x00ED: compose_accent(out, 'i', 2); return;
    case 0x00EE: compose_accent(out, 'i', 3); return;
    case 0x00EF: compose_accent(out, 'i', 6); return;
    case 0x00F1: compose_accent(out, 'n', 4); return;
    case 0x00F2: compose_accent(out, 'o', 1); return;
    case 0x00F3: compose_accent(out, 'o', 2); return;
    case 0x00F4: compose_accent(out, 'o', 3); return;
    case 0x00F5: compose_accent(out, 'o', 4); return;
    case 0x00F6: compose_accent(out, 'o', 6); return;
    case 0x00F9: compose_accent(out, 'u', 1); return;
    case 0x00FA: compose_accent(out, 'u', 2); return;
    case 0x00FB: compose_accent(out, 'u', 3); return;
    case 0x00FC: compose_accent(out, 'u', 6); return;
    case 0x00FD:
    case 0x00FF: compose_accent(out, 'y', 2); return;
    default: {
        int ext = latin_ext_index(cp);
        if (ext >= 0) {
            compose_accent(out, LATIN_EXT[ext].base, LATIN_EXT[ext].accent);
            return;
        }
        memcpy(out, FONT8['?' - 32], 8);
        return;
    }
    }
}

static void put_px(unsigned char* rgba, int w, int h, int x, int y,
                   unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    unsigned char* p;
    if ((unsigned)x >= (unsigned)w || (unsigned)y >= (unsigned)h) return;
    p = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4u;
    if (a == 255) {
        p[0] = r; p[1] = g; p[2] = b; p[3] = 255;
        return;
    }
    if (a == 0) return;
    {
        unsigned int ia = 255u - a;
        p[0] = (unsigned char)((r * a + p[0] * ia) / 255u);
        p[1] = (unsigned char)((g * a + p[1] * ia) / 255u);
        p[2] = (unsigned char)((b * a + p[2] * ia) / 255u);
        p[3] = (unsigned char)(a + p[3] * ia / 255u);
    }
}

static void fill_rect(unsigned char* rgba, int w, int h, int x, int y, int rw, int rh,
                      unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    int yy, xx;
    for (yy = 0; yy < rh; yy++)
        for (xx = 0; xx < rw; xx++)
            put_px(rgba, w, h, x + xx, y + yy, r, g, b, a);
}

static void stroke_rect(unsigned char* rgba, int w, int h, int x, int y, int rw, int rh,
                        int thickness, unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    fill_rect(rgba, w, h, x, y, rw, thickness, r, g, b, a);
    fill_rect(rgba, w, h, x, y + rh - thickness, rw, thickness, r, g, b, a);
    fill_rect(rgba, w, h, x, y, thickness, rh, r, g, b, a);
    fill_rect(rgba, w, h, x + rw - thickness, y, thickness, rh, r, g, b, a);
}

static void draw_diag_streak(unsigned char* rgba, int w, int h, int x0, int y0, int len,
                             int thickness, unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    int i, t;
    for (i = 0; i < len; i++) {
        int px = x0 + i;
        int py = y0 - (i / 3);
        for (t = 0; t < thickness; t++) {
            put_px(rgba, w, h, px, py + t, r, g, b, a);
        }
    }
}

#include "trophy_text.h"

/* Capital height of the two text sizes the card uses, for the language font. */
static float cap_height(int scale) { return scale > 1 ? 14.5f : 8.5f; }

static int utf8_text_width(const char* text, int scale, int tracking)
{
    const char* p = text;
    int width = 0;
    unsigned int cp;
    if (!text) return 0;
    if (tt_ready()) {
        const TtStyle s = { cap_height(scale), 1.f, tracking > 0 ? .5f : 0.f };
        return (int)(tt_width(text, text + strlen(text), &s) + .999f);
    }
    while ((cp = utf8_next(&p)) != 0) {
        (void)cp;
        width += 8 * scale + tracking;
    }
    if (width > 0) width -= tracking;
    return width;
}

static void draw_text_utf8(unsigned char* rgba, int w, int h, int x, int y, int max_x,
                           const char* text, unsigned char r, unsigned char g, unsigned char b,
                           int scale, int tracking)
{
    const char* p = text;
    int cx = x;
    unsigned int cp;
    if (!text) return;
    if (tt_ready()) {
        TtStyle s = { cap_height(scale), 1.f, tracking > 0 ? .5f : 0.f };
        const char* end = text + strlen(text);
        while (tt_width(text, end, &s) > (float)(max_x - x)) {   /* narrower, then smaller */
            if (s.narrow > .72f) s.narrow -= .02f;
            else if (s.cap > cap_height(scale) * .7f) s.cap -= .25f;
            else break;
        }
        tt_draw(rgba, w, h, (float)x, y + 7 * scale, text, end, &s, r, g, b);
        return;
    }
    while ((cp = utf8_next(&p)) != 0) {
        unsigned char glyph[8];
        int row, col, sy, sx;
        if (cx + 8 * scale > max_x) break;
        glyph_for_codepoint(cp, glyph);
        for (row = 0; row < 8; row++) {
            for (col = 0; col < 8; col++) {
                if (glyph[row] & (0x80 >> col)) {
                    for (sy = 0; sy < scale; sy++)
                        for (sx = 0; sx < scale; sx++)
                            put_px(rgba, w, h, cx + col * scale + sx, y + row * scale + sy, r, g, b, 255);
                }
            }
        }
        cx += 8 * scale + tracking;
    }
}

/* Draws UTF-8 text wrapped up to max_lines at word boundaries without clipping words mid-letter. */
static void draw_text_wrapped(unsigned char* rgba, int w, int h, int x, int y, int max_w,
                              int line_h, int max_lines, const char* text,
                              unsigned char r, unsigned char g, unsigned char b,
                              int scale, int tracking)
{
    char line[256];
    int line_idx = 0;
    const char* p = text;
    int char_step = 8 * scale + tracking;
    int max_chars = char_step > 0 ? max_w / char_step : 1;
    if (tt_ready()) {
        tt_paragraph(rgba, w, h, x, y + 7 * scale, max_w, line_h, max_lines, text, cap_height(scale) - 1.f, r, g, b);
        return;
    }
    if (max_chars < 4) max_chars = 4;

    while (*p && line_idx < max_lines) {
        const char* start = p;
        const char* last_space = NULL;
        const char* cur = p;
        int chars = 0;
        size_t copy_len;

        while (*start == ' ') { start++; }
        cur = start;
        if (!*cur) break;

        while (*cur && chars < max_chars) {
            const char* prev = cur;
            unsigned int cp = utf8_next(&cur);
            if (cp == '\n') {
                last_space = prev;
                break;
            }
            if (cp == ' ') last_space = prev;
            chars++;
        }

        if (*cur && last_space && last_space > start && line_idx + 1 < max_lines) {
            copy_len = (size_t)(last_space - start);
            p = last_space + 1;
        } else {
            copy_len = (size_t)(cur - start);
            p = cur;
        }
        if (copy_len >= sizeof line) copy_len = sizeof line - 1;
        memcpy(line, start, copy_len);
        line[copy_len] = 0;

        /* Trim trailing spaces and append ellipsis if truncated on last line. */
        while (copy_len > 0 && line[copy_len - 1] == ' ') line[--copy_len] = 0;
        if (*p && line_idx + 1 == max_lines && copy_len >= 3 && copy_len + 3 < sizeof line) {
            line[copy_len - 1] = 0;
            strcat(line, "\xE2\x80\xA6");
        }

        draw_text_utf8(rgba, w, h, x, y + line_idx * line_h, x + max_w,
                       line, r, g, b, scale, tracking);
        line_idx++;
    }
}

/* Bilinear downsampling preserves crisp anti-aliased trophy icon artwork. */
static void blit_icon_bilinear(unsigned char* dst, int dw, int dh, int x, int y, int size,
                               const unsigned char* icon, int iw, int ih)
{
    int yy, xx;
    if (!icon || iw <= 0 || ih <= 0 || size <= 0) return;
    for (yy = 0; yy < size; yy++) {
        float sy = ((float)yy + 0.5f) * (float)ih / (float)size - 0.5f;
        int y0 = (int)sy;
        float fy = sy - (float)y0;
        int y1;
        if (y0 < 0) { y0 = 0; fy = 0.f; }
        y1 = y0 + 1 < ih ? y0 + 1 : ih - 1;
        for (xx = 0; xx < size; xx++) {
            float sx = ((float)xx + 0.5f) * (float)iw / (float)size - 0.5f;
            int x0 = (int)sx;
            float fx = sx - (float)x0;
            int x1;
            const unsigned char *p00, *p10, *p01, *p11;
            float w00, w10, w01, w11;
            unsigned char r, g, b, a;
            if (x0 < 0) { x0 = 0; fx = 0.f; }
            x1 = x0 + 1 < iw ? x0 + 1 : iw - 1;
            p00 = icon + ((size_t)y0 * (size_t)iw + (size_t)x0) * 4u;
            p10 = icon + ((size_t)y0 * (size_t)iw + (size_t)x1) * 4u;
            p01 = icon + ((size_t)y1 * (size_t)iw + (size_t)x0) * 4u;
            p11 = icon + ((size_t)y1 * (size_t)iw + (size_t)x1) * 4u;
            w00 = (1.f - fx) * (1.f - fy);
            w10 = fx * (1.f - fy);
            w01 = (1.f - fx) * fy;
            w11 = fx * fy;
            r = (unsigned char)(p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11);
            g = (unsigned char)(p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11);
            b = (unsigned char)(p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11);
            a = (unsigned char)(p00[3] * w00 + p10[3] * w10 + p01[3] * w01 + p11[3] * w11);
            put_px(dst, dw, dh, x + xx, y + yy, r, g, b, a);
        }
    }
}

static const char* grade_label(int grade)
{
    switch (grade) {
    case SCE_NP_TROPHY_GRADE_PLATINUM: return tt.label[4];
    case SCE_NP_TROPHY_GRADE_GOLD: return tt.label[3];
    case SCE_NP_TROPHY_GRADE_SILVER: return tt.label[2];
    default: return tt.label[1];
    }
}

static void grade_color(int grade, unsigned char* r, unsigned char* g, unsigned char* b)
{
    switch (grade) {
    case SCE_NP_TROPHY_GRADE_GOLD: *r = 255; *g = 199; *b = 44; break;
    case SCE_NP_TROPHY_GRADE_SILVER: *r = 202; *g = 216; *b = 236; break;
    case SCE_NP_TROPHY_GRADE_PLATINUM: *r = 172; *g = 228; *b = 255; break;
    default: *r = 214; *g = 134; *b = 58; break;
    }
}

static void start_next_locked(void)
{
    Queued* slot;
    if (g.showing || g.count <= 0) return;
    slot = &g.q[g.head];
    free(g.icon_live);
    g.icon_live = slot->icon_copy;
    slot->icon_copy = NULL;
    slot->notice.icon_rgba = g.icon_live;
    g.q[g.head] = *slot;
    g.showing = 1;
    g.shown_at = now_sec();
}

int trophy_overlay_raster(unsigned char* rgba, int w, int h, int* slide_px, float* alpha)
{
    double t, elapsed, dur;
    float a = 1.f;
    int slide = 0;
    int remaining_queued = 0;
    TrophyOverlayNotice n;
    const char* disp_name;
    const char* disp_detail;
    unsigned char gr, gg, gb;
    int y, x;

    if (!rgba || w <= 0 || h <= 0) return 0;
    if (!g.configured) trophy_overlay_configure_from_env();

    overlay_lock();
    if (!g.showing) start_next_locked();
    if (!g.showing) {
        overlay_unlock();
        return 0;
    }
    n = g.q[g.head].notice;
    n.icon_rgba = g.icon_live;
    remaining_queued = g.count > 1 ? g.count - 1 : 0;
    elapsed = now_sec() - g.shown_at;
    dur = g.duration_ms / 1000.0;
    if (elapsed >= dur) {
        free(g.q[g.head].icon_copy);
        g.head = (g.head + 1) % QUEUE_MAX;
        g.count--;
        g.showing = 0;
        free(g.icon_live);
        g.icon_live = NULL;
        if (g.count > 0) start_next_locked();
        if (!g.showing) {
            overlay_unlock();
            return 0;
        }
        n = g.q[g.head].notice;
        n.icon_rgba = g.icon_live;
        remaining_queued = g.count > 1 ? g.count - 1 : 0;
        elapsed = 0;
    }
    overlay_unlock();

    /* Without the language font only the 8x8 Latin font is left, and with it other
     * scripts need the English text. Name and detail switch together so one card
     * never shows two languages. */
    if (n.name_en[0] && (tt_ready() ? !tt_covers(n.name) || !tt_covers(n.detail)
                                    : has_non_latin_glyphs(n.name) || has_non_latin_glyphs(n.detail))) {
        disp_name = n.name_en;
        disp_detail = n.detail_en;
    } else {
        disp_name = n.name;
        disp_detail = n.detail;
    }

    if (n.message) {
        tt_ready();         /* loads the labels */
        disp_name = tt.label[TT_MESSAGE];
        disp_detail = tt.label[TT_MESSAGE + 1];
    }
    grade_color(n.grade, &gr, &gg, &gb);
    if (n.message) { gr = 30; gg = 200; gb = 255; }

    t = elapsed;
    if (g.animations) {
        if (t < 0.35) {
            float u = (float)(t / 0.35);
            float inv = 1.f - u;
            slide = (int)(inv * inv * inv * 300.f);
            a = u;
        } else if (t > dur - 0.35) {
            float u = (float)((dur - t) / 0.35);
            float inv;
            if (u < 0.f) u = 0.f;
            inv = 1.f - u;
            slide = (int)(inv * inv * 240.f);
            a = u;
        }
    }

    /* Dark cobalt vertical gradient card (opaque for Vulkan blit compatibility). */
    for (y = 0; y < h; y++) {
        float yf = (float)y / (float)(h > 1 ? h - 1 : 1);
        unsigned char br = (unsigned char)(10 + (1.f - yf) * 8);
        unsigned char bg = (unsigned char)(20 + (1.f - yf) * 18);
        unsigned char bb = (unsigned char)(46 + (1.f - yf) * 34);
        unsigned char* row = rgba + (size_t)y * (size_t)w * 4u;
        for (x = 0; x < w; x++) {
            float xf = (float)x / (float)(w > 1 ? w - 1 : 1);
            float left_boost = xf < 0.25f ? (0.25f - xf) * 2.2f : 0.f;
            row[x * 4 + 0] = (unsigned char)(br + left_boost * 6);
            row[x * 4 + 1] = (unsigned char)(bg + left_boost * 14);
            row[x * 4 + 2] = (unsigned char)(bb + left_boost * 24);
            row[x * 4 + 3] = 255;
        }
    }

    /* Subtle Sonic speed streaks in background */
    draw_diag_streak(rgba, w, h, 380, 44, 150, 2, 30, 200, 255, 28);
    draw_diag_streak(rgba, w, h, 460, 128, 190, 2, 30, 200, 255, 24);
    draw_diag_streak(rgba, w, h, 520, 86, 170, 1, 255, 199, 44, 24);

    /* Subtle golden shimmer sweep during card entrance */
    if (g.animations && t < 0.85) {
        int sx = -40 + (int)(t * 980.0);
        int sy;
        for (sy = 4; sy < h - 4; sy++) {
            int slant = (h - sy) / 4;
            fill_rect(rgba, w, h, sx + slant, sy, 26, 1, 255, 232, 148, 34);
            fill_rect(rgba, w, h, sx + slant + 8, sy, 10, 1, 255, 250, 210, 44);
        }
    }

    /* Clean frame: left grade accent bar + top gold rule + subtle border */
    stroke_rect(rgba, w, h, 0, 0, w, h, 2, 38, 72, 138, 255);
    fill_rect(rgba, w, h, 0, 0, w, 3, 255, 199, 44, 255);
    fill_rect(rgba, w, h, 0, h - 3, w, 3, 30, 200, 255, 255);
    fill_rect(rgba, w, h, 0, 0, 10, h, gr, gg, gb, 255);
    fill_rect(rgba, w, h, 10, 0, 3, h, 30, 200, 255, 160);

    if (n.message) {
        draw_text_utf8(rgba, w, h, 34, 26, w - 20, disp_name, 246, 250, 255, 2, 0);
        draw_text_wrapped(rgba, w, h, 34, 62, w - 60, 24, 3, disp_detail, 170, 194, 232, 2, -1);
        goto drawn;
    }
    /* Trophy icon frame (square, zero aspect distortion, bilinear sampled) */
    {
        int icon_x = 28, icon_y = 32, icon_sz = 114;
        fill_rect(rgba, w, h, icon_x - 4, icon_y - 4, icon_sz + 8, icon_sz + 8, 7, 13, 31, 255);
        stroke_rect(rgba, w, h, icon_x - 4, icon_y - 4, icon_sz + 8, icon_sz + 8, 2, gr, gg, gb, 255);
        if (n.icon_rgba && n.icon_w > 0 && n.icon_h > 0) {
            blit_icon_bilinear(rgba, w, h, icon_x, icon_y, icon_sz, n.icon_rgba, n.icon_w, n.icon_h);
        } else {
            /* Clean golden ring placeholder when an icon is absent */
            fill_rect(rgba, w, h, icon_x + 28, icon_y + 28, 58, 58, 255, 199, 44, 255);
            fill_rect(rgba, w, h, icon_x + 38, icon_y + 38, 38, 38, 12, 24, 54, 255);
        }
    }

    /* Top row: eyebrow + right-aligned metallic grade badge */
    {
        const char* gtxt = grade_label(n.grade);
        int gw = utf8_text_width(gtxt, 1, 1) + 20;
        int gx = w - gw - 20;
        int gy = 18;
        draw_text_utf8(rgba, w, h, 162, 21, gx - 12, tt.label[0],
                       255, 199, 44, 2, 0);
        fill_rect(rgba, w, h, gx, gy, gw, 22, (unsigned char)(gr / 5), (unsigned char)(gg / 5), (unsigned char)(gb / 5), 255);
        stroke_rect(rgba, w, h, gx, gy, gw, 22, 1, gr, gg, gb, 255);
        draw_text_utf8(rgba, w, h, gx + 10, gy + 7, w - 16, gtxt, gr, gg, gb, 1, 1);
    }

    /* Title (bright white, 2x scale for crisp legibility) */
    draw_text_utf8(rgba, w, h, 162, 50, w - 20, disp_name,
                   246, 250, 255, 2, 0);

    /* Description (word-wrapped cleanly up to 2 lines) */
    draw_text_wrapped(rgba, w, h, 162, 82, w - 186, 22, 2, disp_detail,
                      170, 194, 232, 2, -1);

    /* Footer: real Unicode middle dot U+00B7 — zero "??"! */
    draw_text_utf8(rgba, w, h, 162, 146, w - 120, "SONIC 4 \xC2\xB7 EPISODE I",
                   30, 200, 255, 1, 1);

    /* Simultaneous queue counter pill (+N) */
    if (remaining_queued > 0) {
        char qbuf[24];
        int qw, qx, qy = 140;
        snprintf(qbuf, sizeof qbuf, "+%d", remaining_queued);
        qw = utf8_text_width(qbuf, 1, 1) + 16;
        qx = w - qw - 20;
        fill_rect(rgba, w, h, qx, qy, qw, 20, 18, 44, 98, 255);
        stroke_rect(rgba, w, h, qx, qy, qw, 20, 1, 30, 200, 255, 255);
        draw_text_utf8(rgba, w, h, qx + 8, qy + 6, w - 16, qbuf, 220, 240, 255, 1, 1);
    }

drawn:
    /* Keep the card readable on the opaque Vulkan blit. OpenGL still fades
     * through the shader uniform; here alpha only dims the pixels a little. */
    if (a < 0.999f) {
        int p;
        float vis = 0.40f + 0.60f * a;
        for (p = 0; p < w * h; p++) {
            rgba[p * 4 + 0] = (unsigned char)(rgba[p * 4 + 0] * vis);
            rgba[p * 4 + 1] = (unsigned char)(rgba[p * 4 + 1] * vis);
            rgba[p * 4 + 2] = (unsigned char)(rgba[p * 4 + 2] * vis);
            rgba[p * 4 + 3] = 255;
        }
    }

    if (slide_px) *slide_px = slide;
    if (alpha) *alpha = a;
    return 1;
}
