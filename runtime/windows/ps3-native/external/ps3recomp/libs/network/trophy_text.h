/* Text of the trophy notification in the language chosen in the launcher.
 *
 * SONIC4_FONT       one font file that holds every character of that language
 * SONIC4_L10N_TEXT  "identifier<TAB>text" lines (trophy.unlocked, trophy.gold, ...)
 *
 * Both are written by the launcher (docs/global-localization/CONTRACT.md) and read
 * once. Included by trophy_overlay.c only. */
#ifndef TROPHY_TEXT_H
#define TROPHY_TEXT_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "../font/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

enum { TT_LABELS = 7, TT_MESSAGE = 5, TT_GLYPHS = 512 };

typedef struct TtGlyph {
    int glyph, sx, sy;      /* scales in 1/64 of the unit scale below; 0,0 = empty */
    int x0, y0, w, h;
    unsigned char* a;
} TtGlyph;

static struct {
    int tried, ready;
    unsigned char* data;
    stbtt_fontinfo font;
    float per_cap;          /* font units -> 1 pixel of capital height */
    char label[TT_LABELS][256];
    TtGlyph cache[TT_GLYPHS];
} tt = { .label = { "TROPHY UNLOCKED", "BRONZE", "SILVER", "GOLD", "PLATINUM",
    "No motion sensor found",
    "The Special Stage is set to use one. To play with the buttons, change it in Help & Options, Settings." } };

static FILE* tt_open(const char* name)
{
#ifdef _WIN32
    wchar_t key[64];
    const wchar_t* path;
    size_t i = 0;
    for (; name[i] && i < 63; i++) key[i] = (wchar_t)name[i];
    key[i] = 0;
    path = _wgetenv(key);
    if (!path || !*path) return NULL;
    { FILE* f = _wfopen(path, L"rb");
#else
    const char* path = getenv(name);
    if (!path || !*path) return NULL;
    { FILE* f = fopen(path, "rb");
#endif
      if (!f) fprintf(stderr, "[trophy] ERROR: the file named by %s cannot be opened\n", name);
      return f; }
}

static void tt_load_labels(void)
{
    static const char* const ids[TT_LABELS] = {
        "trophy.unlocked", "trophy.bronze", "trophy.silver", "trophy.gold", "trophy.platinum",
        "motion.none", "motion.none_help" };
    char line[640];
    int found = 0, i;
    FILE* f = tt_open("SONIC4_L10N_TEXT");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char* text = strchr(line, '\t');
        if (!text) continue;
        *text++ = 0;
        text[strcspn(text, "\r\n")] = 0;
        for (i = 0; i < TT_LABELS; i++)
            if (!strcmp(line, ids[i]) && *text && strlen(text) < sizeof tt.label[i]) {
                strcpy(tt.label[i], text);
                found |= 1 << i;
            }
    }
    fclose(f);
    for (i = 0; i < TT_LABELS; i++)
        if (!(found & 1 << i)) fprintf(stderr, "[l10n] missing text: %s\n", ids[i]);
}

/* 1 when the font of the chosen language is available. */
static int tt_ready(void)
{
    FILE* f;
    long size;
    int y1 = 0;
    if (tt.tried) return tt.ready;
    tt.tried = 1;
    tt_load_labels();
    f = tt_open("SONIC4_FONT");
    if (!f) return 0;
    if (!fseek(f, 0, SEEK_END) && (size = ftell(f)) > 0 && size < 32 << 20 && !fseek(f, 0, SEEK_SET) &&
        (tt.data = (unsigned char*)malloc((size_t)size)) != NULL &&
        fread(tt.data, 1, (size_t)size, f) == (size_t)size &&
        stbtt_GetFontOffsetForIndex(tt.data, 0) >= 0 &&
        stbtt_InitFont(&tt.font, tt.data, stbtt_GetFontOffsetForIndex(tt.data, 0)) &&
        stbtt_GetCodepointBox(&tt.font, 'H', NULL, NULL, NULL, &y1) && y1 > 0) {
        tt.per_cap = 1.f / (float)y1;
        tt.ready = 1;
    } else {
        fprintf(stderr, "[trophy] ERROR: SONIC4_FONT is not a usable font\n");
        free(tt.data);
        tt.data = NULL;
    }
    fclose(f);
    return tt.ready;
}

static int tt_covers(const char* text)
{
    unsigned int cp;
    while ((cp = utf8_next(&text)) != 0)
        if (cp > ' ' && !stbtt_FindGlyphIndex(&tt.font, (int)cp)) {
            static unsigned int told;
            if (told != cp) fprintf(stderr, "[l10n] no glyph for U+%04X\n", cp);
            told = cp;
            return 0;
        }
    return 1;
}

typedef struct TtStyle { float cap, narrow, track; } TtStyle;

static float tt_advance(unsigned int cp, const TtStyle* s)
{
    int adv = 0;
    stbtt_GetCodepointHMetrics(&tt.font, (int)cp, &adv, NULL);
    return (float)adv * tt.per_cap * s->cap * s->narrow + s->track;
}

static float tt_width(const char* text, const char* end, const TtStyle* s)
{
    float w = 0;
    while (text < end) {
        const unsigned int cp = utf8_next(&text);
        if (!cp) break;
        w += tt_advance(cp, s);
    }
    return w;
}

static const TtGlyph* tt_glyph(unsigned int cp, const TtStyle* s)
{
    const int glyph = stbtt_FindGlyphIndex(&tt.font, (int)cp);
    const int sx = (int)(s->cap * s->narrow * 64.f + .5f), sy = (int)(s->cap * 64.f + .5f);
    const unsigned slot = ((unsigned)glyph * 31u + (unsigned)sx * 7u + (unsigned)sy) % TT_GLYPHS;
    TtGlyph* c = &tt.cache[slot];
    int x1, y1;
    if (c->sy && c->glyph == glyph && c->sx == sx && c->sy == sy) return c;
    free(c->a);
    c->glyph = glyph; c->sx = sx; c->sy = sy;
    {
        const float fx = (float)sx / 64.f * tt.per_cap, fy = (float)sy / 64.f * tt.per_cap;
        stbtt_GetGlyphBitmapBox(&tt.font, glyph, fx, fy, &c->x0, &c->y0, &x1, &y1);
        c->w = x1 - c->x0; c->h = y1 - c->y0;
        c->a = c->w > 0 && c->h > 0 ? (unsigned char*)calloc((size_t)c->w, (size_t)c->h) : NULL;
        if (c->a) stbtt_MakeGlyphBitmap(&tt.font, c->a, c->w, c->h, c->w, fx, fy, glyph);
    }
    return c;
}

static void tt_draw(unsigned char* rgba, int w, int h, float x, int base, const char* text, const char* end,
                    const TtStyle* s, unsigned char r, unsigned char g, unsigned char b)
{
    while (text < end) {
        const unsigned int cp = utf8_next(&text);
        const TtGlyph* q;
        int i, j;
        if (!cp) break;
        q = tt_glyph(cp, s);
        if (q->a)
            for (j = 0; j < q->h; j++)
                for (i = 0; i < q->w; i++)
                    put_px(rgba, w, h, (int)(x + .5f) + q->x0 + i, base + q->y0 + j, r, g, b, q->a[j * q->w + i]);
        x += tt_advance(cp, s);
    }
}

/* Chinese and Japanese have no spaces; Korean breaks at them like Latin. */
static int tt_ideograph(unsigned int c)
{
    return (c >= 0x2E80 && c <= 0x30FF) || (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xFF00 && c <= 0xFFEF);
}

static int tt_one_of(unsigned int c, const char* set)
{
    unsigned int k;
    while ((k = utf8_next(&set)) != 0) if (k == c) return 1;
    return 0;
}

static int tt_may_break(unsigned int a, unsigned int b)
{
    if (a == ' ') return 1;
    if (b == ' ' || !(tt_ideograph(a) || tt_ideograph(b))) return 0;
    return !tt_one_of(b, "\xE3\x80\x81\xE3\x80\x82\xEF\xBC\x8C\xEF\xBC\x8E\xEF\xBC\x9A\xEF\xBC\x9B\xEF\xBC\x9F\xEF\xBC\x81"
                         "\xEF\xBC\x89\xE3\x80\x8D\xE3\x80\x8F\xE3\x80\x8B\xE3\x83\xBC\xE3\x82\x83\xE3\x82\x85\xE3\x82\x87"
                         "\xE3\x81\xA3\xE3\x83\x83\xE3\x83\xA3\xE3\x83\xA5\xE3\x83\xA7,.:;?!)%") &&
           !tt_one_of(a, "\xEF\xBC\x88\xE3\x80\x8C\xE3\x80\x8E\xE3\x80\x8A(");
}

/* Splits `text` into at most `max` lines; returns the number needed, max + 1 when more. */
static int tt_wrap(const char* text, float width, const TtStyle* s, int max, const char* from[], const char* to[])
{
    int n = 0;
    while (*text) {
        const char *p = text, *cut = NULL, *resume = NULL, *last;
        float w = 0;
        unsigned int prev = 0;
        if (n == max) return max + 1;
        for (;;) {
            unsigned int cp;
            last = p;
            cp = utf8_next(&p);
            if (!cp || cp == '\n') { cut = last; resume = cp ? p : last; break; }
            if (prev && tt_may_break(prev, cp)) { cut = last; resume = last; }
            w += tt_advance(cp, s);
            if (cp != ' ' && w > width + .5f) {
                if (!cut) return max + 1;   /* one word wider than the line */
                break;
            }
            prev = cp;
        }
        while (cut > text && cut[-1] == ' ') cut--;
        from[n] = text; to[n++] = cut;
        while (*resume == ' ') resume++;
        text = resume;
    }
    return n;
}

/* Whole text inside `width` x `max` lines: narrower first, then a little smaller. */
static void tt_paragraph(unsigned char* rgba, int w, int h, int x, int base, int width, int pitch, int max,
                         const char* text, float cap, unsigned char r, unsigned char g, unsigned char b)
{
    const char *from[4], *to[4];
    TtStyle s = { cap, 1.f, 0.f };
    int n, i;
    while ((n = tt_wrap(text, (float)width, &s, max, from, to)) > max) {
        if (s.narrow > .76f) s.narrow -= .03f;
        else if (s.cap > cap * .7f) s.cap -= cap * .03f;
        else { fprintf(stderr, "[l10n] text does not fit the notification: %s\n", text); break; }
    }
    for (i = 0; i < n && i < max; i++) tt_draw(rgba, w, h, (float)x, base + i * pitch, from[i], to[i], &s, r, g, b);
}

#endif
