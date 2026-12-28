/* perf_panel.c -- see perf_panel.h. */
#include "perf_panel.h"
#include "perf_overlay_font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "stb_truetype.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

/* ---- settings ----------------------------------------------------------- */

static const struct { const char* name; uint32_t bit; } kMetrics[] = {
    { "fps", PERF_M_FPS }, { "frametime", PERF_M_FRAMETIME }, { "stats", PERF_M_STATS },
    { "graph", PERF_M_GRAPH }, { "cpu", PERF_M_CPU }, { "gpu", PERF_M_GPU },
    { "ram", PERF_M_RAM }, { "vram", PERF_M_VRAM }, { "temps", PERF_M_TEMPS },
    { "resolution", PERF_M_RES }, { "limit", PERF_M_LIMIT }, { "refresh", PERF_M_REFRESH },
};
static const char* const kCorners[] = { "top-left", "top-right", "bottom-left", "bottom-right" };
static const struct { const char* name; int key; } kKeys[] = {
    { "insert", PERF_KEY_INSERT }, { "delete", PERF_KEY_DELETE }, { "home", PERF_KEY_HOME },
    { "end", PERF_KEY_END }, { "pageup", PERF_KEY_PAGEUP }, { "pagedown", PERF_KEY_PAGEDOWN },
};

void perf_settings_default(perf_settings* s)
{
    memset(s, 0, sizeof *s);
#ifdef __ANDROID__
    s->layout = PERF_LAYOUT_COMPACT;  /* a phone has no room to spare beside the touch controls */
#else
    s->layout = PERF_LAYOUT_EXPANDED;
#endif
    s->corner = PERF_TOP_RIGHT;       /* the game's own counters are on the left */
    s->gesture = 1;
    s->scale = 1.0f;
    s->opacity = 0.6f;
    s->metrics = PERF_M_ALL;
    s->color_text = 0xFFFFFF;
    s->color_background = 0x0A0C10;
    s->color_fps = 0x5BE37D;
    s->color_cpu = 0x4FB4F0;
    s->color_gpu = 0x6FD08C;
    s->color_memory = 0xD58BE0;
    s->key = PERF_KEY_F1 + 2;
    s->mods = PERF_MOD_SHIFT;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

static int same(const char* a, const char* b)
{
    while (*a && lower(*a) == lower(*b)) a++, b++;
    return *a == *b;
}

/* Copies the next piece of *p up to `sep`, without surrounding spaces. */
static int next_piece(const char** p, char sep, char* out, size_t cap)
{
    const char* s = *p;
    const char* e;
    size_t n;
    if (!*s) return 0;
    for (e = s; *e && *e != sep; e++) {}
    *p = *e ? e + 1 : e;
    while (s < e && (*s == ' ' || *s == '\t')) s++;
    while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) e--;
    n = (size_t)(e - s);
    if (n >= cap) n = cap - 1;
    memcpy(out, s, n);
    out[n] = 0;
    return 1;
}

int perf_hotkey_parse(const char* text, int* key, int* mods)
{
    char t[24];
    int k = PERF_KEY_NONE, m = 0;
    size_t i;
    while (next_piece(&text, '+', t, sizeof t)) {
        if (same(t, "ctrl")) m |= PERF_MOD_CTRL;
        else if (same(t, "shift")) m |= PERF_MOD_SHIFT;
        else if (same(t, "alt")) m |= PERF_MOD_ALT;
        else {
            const int c = lower(t[0]);
            const int f = c == 'f' ? atoi(t + 1) : 0;
            if (k) return 0;
            if (f >= 1 && f <= 12 && strlen(t) == (f < 10 ? 2u : 3u)) k = PERF_KEY_F1 + f - 1;
            else if (!t[1] && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')))
                k = c >= 'a' ? c - 32 : c;
            for (i = 0; !k && i < sizeof kKeys / sizeof kKeys[0]; i++)
                if (same(t, kKeys[i].name)) k = kKeys[i].key;
            if (!k) return 0;
        }
    }
    if (!k) return 0;
    *key = k;
    *mods = m;
    return 1;
}

static float number(const char* v, float lo, float hi, float keep)
{
    char* end;
    const double d = strtod(v, &end);
    if (end == v || d != d) return keep;
    return d < lo ? lo : d > hi ? hi : (float)d;
}

static void color(const char* v, uint32_t* out)
{
    char* end;
    unsigned long c;
    if (*v == '#') v++;
    if (strlen(v) != 6) return;
    c = strtoul(v, &end, 16);
    if (!*end) *out = (uint32_t)c;
}

void perf_settings_parse(perf_settings* s, const char* text)
{
    char line[256], key[32], word[32];
    size_t i;
    perf_settings_default(s);
    while (next_piece(&text, '\n', line, sizeof line)) {
        const char* v = line;
        const int on = 1;
        if (line[0] == '#' || !strchr(line, '=') || !next_piece(&v, '=', key, sizeof key)) continue;
        while (*v == ' ' || *v == '\t') v++;
        if (same(key, "enabled")) s->enabled = *v == '1' ? on : 0;
        else if (same(key, "show_unavailable")) s->show_unavailable = *v == '1' ? on : 0;
        else if (same(key, "gesture")) s->gesture = *v == '1' ? on : 0;
        else if (same(key, "layout")) s->layout = same(v, "compact") ? PERF_LAYOUT_COMPACT : PERF_LAYOUT_EXPANDED;
        else if (same(key, "position")) {
            for (i = 0; i < 4; i++) if (same(v, kCorners[i])) s->corner = (int)i;
        } else if (same(key, "scale")) s->scale = number(v, 0.5f, 2.0f, s->scale);
        else if (same(key, "opacity")) s->opacity = number(v, 0.0f, 1.0f, s->opacity);
        else if (same(key, "metrics")) {
            s->metrics = 0;
            while (next_piece(&v, ',', word, sizeof word))
                for (i = 0; i < sizeof kMetrics / sizeof kMetrics[0]; i++)
                    if (same(word, kMetrics[i].name)) s->metrics |= kMetrics[i].bit;
        } else if (same(key, "hotkey")) {
            if (!perf_hotkey_parse(v, &s->key, &s->mods) && same(v, "none")) s->key = PERF_KEY_NONE;
        }
        else if (same(key, "color_text")) color(v, &s->color_text);
        else if (same(key, "color_background")) color(v, &s->color_background);
        else if (same(key, "color_fps")) color(v, &s->color_fps);
        else if (same(key, "color_cpu")) color(v, &s->color_cpu);
        else if (same(key, "color_gpu")) color(v, &s->color_gpu);
        else if (same(key, "color_memory")) color(v, &s->color_memory);
    }
}

/* ---- pixels ------------------------------------------------------------- */

typedef struct {
    uint8_t* px;                  /* NULL while measuring */
    int w, h;
} canvas;

static void over(canvas* c, int x, int y, uint32_t rgb, float a)
{
    uint8_t* p;
    unsigned sa, k;
    if (x < 0 || y < 0 || x >= c->w || y >= c->h || a <= 0.0f) return;
    sa = (unsigned)((a > 1.0f ? 1.0f : a) * 255.0f + 0.5f);
    k = 255u - sa;
    p = c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4u;
    p[0] = (uint8_t)((((rgb >> 16) & 255u) * sa + p[0] * k + 127u) / 255u);
    p[1] = (uint8_t)((((rgb >> 8) & 255u) * sa + p[1] * k + 127u) / 255u);
    p[2] = (uint8_t)(((rgb & 255u) * sa + p[2] * k + 127u) / 255u);
    p[3] = (uint8_t)((255u * sa + p[3] * k + 127u) / 255u);
}

static void round_rect(canvas* c, float x0, float y0, float x1, float y1, float r, uint32_t rgb, float a)
{
    int x, y;
    if (!c->px) return;
    for (y = (int)y0; y < (int)ceilf(y1); y++) {
        const float cy = (float)y + 0.5f, dy = fmaxf(fmaxf(y0 + r - cy, cy - (y1 - r)), 0.0f);
        for (x = (int)x0; x < (int)ceilf(x1); x++) {
            /* Away from the corners and edges the whole row is the same. */
            if (dy <= 0.0f && x > (int)(x0 + r) && x < (int)(x1 - r) - 1) {
                if (x > (int)(x0 + r) + 1) {
                    memcpy(c->px + ((size_t)y * (size_t)c->w + (size_t)x) * 4u,
                           c->px + ((size_t)y * (size_t)c->w + (size_t)x - 1u) * 4u, 4u);
                    continue;
                }
            }
            const float cx = (float)x + 0.5f, dx = fmaxf(fmaxf(x0 + r - cx, cx - (x1 - r)), 0.0f);
            const float d = dx > 0.0f && dy > 0.0f ? sqrtf(dx * dx + dy * dy) : fmaxf(dx, dy);
            over(c, x, y, rgb, a * fminf(fmaxf(r - d + 0.5f, 0.0f), 1.0f));
        }
    }
}

/* Glyph bitmaps per font and size. A size change replaces the least recently
 * used face; with steady settings nothing is allocated. */
enum { FACES = 8, FIRST = 0x20, ASCII = 0x7F - 0x20, EXTRA = 5, GLYPHS = ASCII + EXTRA };
static const int kExtra[EXTRA] = { 0xB0, 0xD7, 0xB7, 0x221E, 0x2013 };
typedef struct {
    float px, scale, digit;
    int bold;
    unsigned used;
    struct { unsigned char* bits; short w, h, x, y; float advance; char ready; } g[GLYPHS];
} face;
static face s_faces[FACES];
static stbtt_fontinfo s_fonts[2];
static int s_fonts_ready;
static unsigned s_clock;
static float s_ink[256];              /* coverage to opacity: thin light strokes, slightly lifted */

static int glyph_index(int code)
{
    int i;
    if (code >= FIRST && code < 0x7F) return code - FIRST;
    for (i = 0; i < EXTRA; i++) if (kExtra[i] == code) return ASCII + i;
    return 0;
}

static face* get_face(int bold, float px)
{
    face* f = &s_faces[0];
    int i, adv, lsb;
    if (!s_fonts_ready) {
        s_fonts_ready = stbtt_InitFont(&s_fonts[0], kPerfFontRegular, 0) &&
                        stbtt_InitFont(&s_fonts[1], kPerfFontBold, 0);
        if (!s_fonts_ready) return NULL;
        for (i = 0; i < 256; i++) s_ink[i] = powf((float)i / 255.0f, 0.85f);
    }
    for (i = 0; i < FACES; i++) {
        if (s_faces[i].px == px && s_faces[i].bold == bold) { s_faces[i].used = ++s_clock; return &s_faces[i]; }
        if (s_faces[i].used < f->used) f = &s_faces[i];
    }
    for (i = 0; i < GLYPHS; i++) stbtt_FreeBitmap(f->g[i].bits, NULL);
    memset(f, 0, sizeof *f);
    f->px = px;
    f->bold = bold;
    f->used = ++s_clock;
    f->scale = stbtt_ScaleForMappingEmToPixels(&s_fonts[bold], px);
    /* Digits all take the width of the widest one, so numbers do not jitter. */
    for (i = '0'; i <= '9'; i++) {
        stbtt_GetCodepointHMetrics(&s_fonts[bold], i, &adv, &lsb);
        f->digit = fmaxf(f->digit, (float)adv * f->scale);
    }
    return f;
}

static int decode(const char** s)
{
    const unsigned char* p = (const unsigned char*)*s;
    if (*p < 0x80) { *s += 1; return *p; }
    if ((*p & 0xE0) == 0xC0 && p[1]) { *s += 2; return ((p[0] & 31) << 6) | (p[1] & 63); }
    if ((*p & 0xF0) == 0xE0 && p[1] && p[2]) {
        *s += 3;
        return ((p[0] & 15) << 12) | ((p[1] & 63) << 6) | (p[2] & 63);
    }
    *s += 1;
    return ' ';
}

/* Draws `text` with its baseline at y and returns the width. */
static float text_at(canvas* c, int bold, float px, float x, float y, const char* text, uint32_t rgb, float a)
{
    face* f = get_face(bold, px);
    const float x0 = x;
    if (!f) return 0.0f;
    while (*text) {
        const int code = decode(&text), i = glyph_index(code);
        const int digit = code >= '0' && code <= '9';
        if (!f->g[i].ready) {
            int adv, lsb, w = 0, h = 0, ox = 0, oy = 0;
            stbtt_GetCodepointHMetrics(&s_fonts[bold], code, &adv, &lsb);
            f->g[i].bits = stbtt_GetCodepointBitmap(&s_fonts[bold], f->scale, f->scale, code, &w, &h, &ox, &oy);
            f->g[i].w = (short)w; f->g[i].h = (short)h; f->g[i].x = (short)ox; f->g[i].y = (short)oy;
            f->g[i].advance = (float)adv * f->scale;
            f->g[i].ready = 1;
        }
        if (c->px && f->g[i].bits) {
            const float off = digit ? (f->digit - f->g[i].advance) * 0.5f : 0.0f;
            const int gx = (int)floorf(x + off + 0.5f) + f->g[i].x, gy = (int)floorf(y + 0.5f) + f->g[i].y;
            const int drop = px >= 24.0f ? 2 : 1;
            int pass, r, col;
            /* A soft shadow keeps the text readable when the background is faint. */
            for (pass = 0; pass < 2; pass++)
                for (r = 0; r < f->g[i].h; r++)
                    for (col = 0; col < f->g[i].w; col++) {
                        const unsigned v = f->g[i].bits[r * f->g[i].w + col];
                        if (!v) continue;
                        if (pass) over(c, gx + col, gy + r, rgb, a * s_ink[v]);
                        else over(c, gx + col, gy + r + drop, 0x000000, 0.45f * (float)v / 255.0f);
                    }
        }
        x += digit ? f->digit : f->g[i].advance;
    }
    return x - x0;
}

static float text_width(int bold, float px, const char* text)
{
    canvas none = { NULL, 0, 0 };
    return text_at(&none, bold, px, 0.0f, 0.0f, text, 0, 0.0f);
}

static void text_right(canvas* c, int bold, float px, float right, float y, const char* text, uint32_t rgb, float a)
{
    text_at(c, bold, px, right - text_width(bold, px, text), y, text, rgb, a);
}

static void frame_graph(canvas* c, const perf_values* v, float x0, float y0, float x1, float y1,
                        float stroke, uint32_t rgb)
{
    const int left = (int)floorf(x0 + 0.5f), cols = (int)(x1 - x0);
    const float target = v->target_ms > 0.0f ? v->target_ms : 16.7f, h = y1 - y0 - stroke;
    float top = target * 2.2f, peak = 0.0f, prev = -1.0f;
    int i, x;
    if (!c->px || cols < 4 || h < 4.0f) return;
    for (i = 0; i < v->graph_count; i++) peak = fmaxf(peak, v->graph[i]);
    /* Fixed steps, so the scale does not breathe with every frame. */
    while (top < peak && top < target * 8.0f) top *= 2.0f;
    for (x = 0; x < cols; x++)
        if ((x / (int)fmaxf(stroke * 3.0f, 3.0f)) % 2 == 0)
            over(c, left + x, (int)(y1 - stroke * 0.5f - h * target / top), 0xFFFFFF, 0.22f);
    for (x = 0; x < cols; x++) {
        /* The newest frame is at the right edge. A column covering several frames
         * shows the slowest, so a hitch is never averaged away. */
        const int from = PERF_GRAPH_FRAMES * x / cols, to = PERF_GRAPH_FRAMES * (x + 1) / cols;
        float ms = -1.0f, y, hi, lo;
        int row;
        for (i = from; i < (to > from ? to : from + 1); i++) {
            const int k = i - (PERF_GRAPH_FRAMES - v->graph_count);
            if (k >= 0) ms = fmaxf(ms, v->graph[k]);
        }
        if (ms < 0.0f) continue;
        y = y1 - stroke * 0.5f - h * fminf(ms / top, 1.0f);
        if (prev < 0.0f) prev = y;
        hi = fminf(prev, y) - stroke * 0.5f;
        lo = fmaxf(prev, y) + stroke * 0.5f;
        for (row = (int)floorf(hi); row < (int)ceilf(y1); row++) {
            const float line = fminf((float)row + 1.0f, lo) - fmaxf((float)row, hi);
            const float fade = 0.20f * (1.0f - ((float)row - y0) / (y1 - y0));
            over(c, left + x, row, rgb, fmaxf(fminf(line, 1.0f), row >= (int)lo ? fmaxf(fade, 0.04f) : 0.0f));
        }
        prev = y;
    }
}

/* ---- layout ------------------------------------------------------------- */

#define LABEL_ALPHA 0.62f

typedef struct { const char* unit; char num[24]; } reading;

static int shown(const perf_settings* s, float v) { return v >= 0.0f || v == PERF_PENDING || s->show_unavailable; }

static reading read_value(float v, const char* unit, const char* fmt)
{
    reading r;
    r.unit = v == PERF_NA ? "" : unit;
    if (v == PERF_NA) snprintf(r.num, sizeof r.num, "N/A");
    else if (v < 0.0f) snprintf(r.num, sizeof r.num, "\xE2\x80\x93");
    else snprintf(r.num, sizeof r.num, fmt, (double)v);
    return r;
}

static reading read_memory(float mb)
{
    return mb >= 1000.0f ? read_value(mb / 1024.0f, "GB", "%.2f") : read_value(mb, "MB", "%.0f");
}

/* Number ending at `right`, its small unit after it. */
static void put(canvas* c, const perf_settings* s, float f, float right, float y, reading r)
{
    const float a = r.unit[0] ? 1.0f : LABEL_ALPHA;
    text_right(c, 1, f, right, y, r.num, s->color_text, a);
    text_at(c, 0, f * 0.8f, right + f * 0.22f, y, r.unit, s->color_text, LABEL_ALPHA);
}

static uint32_t fps_color(const perf_settings* s, const perf_values* v)
{
    const float target = v->target_ms > 0.0f ? 1000.0f / v->target_ms : 60.0f;
    if (v->fps < 0.0f || v->fps >= target * 0.9f) return s->color_fps;
    return v->fps >= target * 0.6f ? 0xFFC04D : 0xFF6262;
}

static void separator(canvas* c, float x0, float x1, float* y, float f)
{
    int x;
    *y += f * 0.42f;
    if (c->px) for (x = (int)x0; x < (int)x1; x++) over(c, x, (int)*y, 0xFFFFFF, 0.13f);
    *y += f * 0.42f;
}

static void expanded(canvas* c, const perf_settings* s, const perf_values* v, float f, float* out_w, float* out_h)
{
    const uint32_t m = s->metrics;
    const float pad = f * 0.75f, row = f * 1.38f, W = f * 14.2f;
    const float x0 = pad, x1 = W - pad;
    const float unit_b = text_width(0, f * 0.8f, "\xC2\xB0""C") + f * 0.22f;
    const float col_b = x1 - unit_b;           /* temperatures end here */
    const float col_a = x0 + f * 6.6f;         /* percentages and memory end here */
    float y = pad * 0.8f;
    const float start = y;
    int groups = 0;
    char t[48];

    if (m & (PERF_M_FPS | PERF_M_FRAMETIME)) {
        const float big = f * 1.9f, base = y + big * 0.80f;
        reading ms = read_value(v->frame_ms, "ms", "%.1f");
        if (m & PERF_M_FPS) {
            reading r = read_value(v->fps, "", "%.0f");
            const float w = text_at(c, 1, big, x0, base, r.num, fps_color(s, v), 1.0f);
            text_at(c, 1, f * 0.85f, x0 + w + f * 0.3f, base, "FPS", s->color_text, LABEL_ALPHA);
        }
        if (m & PERF_M_FRAMETIME)
            put(c, s, f * 1.1f, x1 - text_width(0, f * 0.88f, "ms") - f * 0.242f, base, ms);
        y += big * 0.80f + f * 0.45f;
        groups = 1;
    }
    if (m & PERF_M_STATS) {
        static const char* const names[3] = { "MIN", "AVG", "MAX" };
        const float vals[3] = { v->fps_min, v->fps_avg, v->fps_max };
        const float small = f * 0.88f, base = y + small, cell = (x1 - x0) / 3.0f;
        int i;
        for (i = 0; i < 3; i++) {
            reading r = read_value(vals[i], "", "%.0f");
            const float lw = text_width(0, small * 0.86f, names[i]) + f * 0.3f;
            const float w = lw + text_width(1, small, r.num);
            /* First cell flush left, last flush right, the middle one centred. */
            const float x = x0 + cell * (float)i + (cell - w) * 0.5f * (float)i;
            text_at(c, 0, small * 0.86f, x, base, names[i], s->color_text, LABEL_ALPHA);
            text_at(c, 1, small, x + lw, base, r.num, s->color_text, 1.0f);
        }
        y += row;
        groups = 1;
    }
    if (m & PERF_M_GRAPH) {
        frame_graph(c, v, x0, y + f * 0.1f, x1, y + f * 2.5f, fmaxf(f * 0.09f, 1.0f), s->color_fps);
        y += f * 2.7f;
        groups = 1;
    }

    {
        const int temps = (m & PERF_M_TEMPS) != 0;
        const struct { const char* name; uint32_t rgb; int use; float a, b; int memory; } rows[] = {
            { "CPU", s->color_cpu, (m & PERF_M_CPU) != 0, v->cpu, v->cpu_c, 0 },
            { "GPU", s->color_gpu, (m & PERF_M_GPU) != 0, v->gpu, v->gpu_c, 0 },
            { "RAM", s->color_memory, (m & PERF_M_RAM) != 0, v->ram_mb, PERF_NA, 1 },
            { "VRAM", s->color_memory, (m & PERF_M_VRAM) != 0, v->vram_mb, PERF_NA, 1 },
            { "BAT", s->color_text, 0, PERF_NA, v->battery_c, 0 },
        };
        int i, first = 1;
        for (i = 0; i < 5; i++) {
            const int a = rows[i].use && shown(s, rows[i].a);
            /* The battery is never offered on a PC, so it is not "unavailable" there. */
            const int b = temps && !rows[i].memory && (i == 4 ? rows[i].b >= 0.0f : shown(s, rows[i].b));
            float base;
            if (!a && !b) continue;
            if (first && groups) separator(c, x0, x1, &y, f);
            first = 0;
            base = y + f;
            text_at(c, 1, f * 0.92f, x0, base, rows[i].name, rows[i].rgb, 1.0f);
            if (a) put(c, s, f, col_a, base, rows[i].memory ? read_memory(rows[i].a) : read_value(rows[i].a, "%", "%.0f"));
            if (b) put(c, s, f, col_b, base, read_value(rows[i].b, "\xC2\xB0""C", "%.0f"));
            y += row;
        }
        if (!first) groups = 1;
    }

    {
        const float small = f * 0.86f, step = f * 1.24f;
        const int split = v->output_w > 0 && (v->output_w != v->render_w || v->output_h != v->render_h);
        int i, first = 1;
        for (i = 0; i < 4; i++) {
            const char* name = NULL;
            if (i == 0 && (m & PERF_M_RES) && v->render_w > 0) {
                name = split ? "Render" : "Resolution";
                snprintf(t, sizeof t, "%d\xC3\x97%d", v->render_w, v->render_h);
            } else if (i == 1 && (m & PERF_M_RES) && v->render_w > 0 && split) {
                name = "Output";
                snprintf(t, sizeof t, "%d\xC3\x97%d", v->output_w, v->output_h);
            } else if (i == 2 && (m & PERF_M_LIMIT)) {
                name = "FPS limit";
                if (v->fps_limit > 0) snprintf(t, sizeof t, "%d", v->fps_limit);
                else snprintf(t, sizeof t, "Unlimited");
            } else if (i == 3 && (m & PERF_M_REFRESH) && shown(s, v->refresh_hz)) {
                name = "Display";
                if (v->refresh_hz < 0.0f) snprintf(t, sizeof t, "N/A");
                else snprintf(t, sizeof t, "%.0f Hz", (double)v->refresh_hz);
            }
            if (!name) continue;
            if (first && groups) separator(c, x0, x1, &y, f);
            first = 0;
            text_at(c, 0, small, x0, y + small, name, s->color_text, LABEL_ALPHA);
            text_right(c, 0, small, x1, y + small, t, s->color_text, 0.92f);
            y += step;
        }
    }
    *out_w = y > start ? W : 0.0f;
    *out_h = y > start ? y + pad * 0.55f : 0.0f;
}

/* One strip of readings, on more lines when the screen is too narrow. */
static void compact(canvas* c, const perf_settings* s, const perf_values* v, float f, float max_w,
                    float* out_w, float* out_h)
{
    const uint32_t m = s->metrics;
    const int temps = (m & PERF_M_TEMPS) != 0;
    const float pad = f * 0.6f, gap = f * 0.95f, line = f * 1.45f;
    const float digit = text_width(1, f, "0"), inner = f * 0.4f;
    float x = pad, y = pad * 0.62f, widest = 0.0f;
    int i;
    for (i = 0; i < 8; i++) {
        const char* name = NULL;
        uint32_t rgb = s->color_text;
        reading r[2];
        float room[2] = { 0.0f, 0.0f }, w, cx, base;
        int n = 0, j;
        if (i == 0 && (m & PERF_M_FPS)) {
            name = "FPS"; rgb = s->color_fps;
            r[n] = read_value(v->fps, "", "%.0f"); room[n++] = digit * 3.0f;
        } else if (i == 1 && (m & PERF_M_FRAMETIME)) {
            name = "";
            r[n] = read_value(v->frame_ms, "ms", "%.1f"); room[n++] = digit * 3.35f;
        } else if (i == 2 && (m & PERF_M_GRAPH)) {
            name = "";
        } else if (i == 3 || i == 4) {
            const float use = i == 3 ? v->cpu : v->gpu, deg = i == 3 ? v->cpu_c : v->gpu_c;
            if ((m & (i == 3 ? PERF_M_CPU : PERF_M_GPU)) && shown(s, use)) {
                r[n] = read_value(use, "%", "%.0f"); room[n++] = digit * 3.0f;
            }
            if (temps && shown(s, deg)) { r[n] = read_value(deg, "\xC2\xB0""C", "%.0f"); room[n++] = digit * 2.6f; }
            if (n) { name = i == 3 ? "CPU" : "GPU"; rgb = i == 3 ? s->color_cpu : s->color_gpu; }
        } else if (i == 5 || i == 6) {
            const float mb = i == 5 ? v->ram_mb : v->vram_mb;
            if ((m & (i == 5 ? PERF_M_RAM : PERF_M_VRAM)) && shown(s, mb)) {
                name = i == 5 ? "RAM" : "VRAM"; rgb = s->color_memory;
                r[n] = read_memory(mb); room[n++] = digit * 3.35f;
            }
        } else if (i == 7 && temps && v->battery_c >= 0.0f) {
            name = "BAT";
            r[n] = read_value(v->battery_c, "\xC2\xB0""C", "%.0f"); room[n++] = digit * 2.1f;
        }
        if (!name) continue;
        w = name[0] ? text_width(1, f * 0.88f, name) + inner : 0.0f;
        if (!n) w += f * 5.6f;
        for (j = 0; j < n; j++)
            w += room[j] + f * 0.22f + (r[j].unit[0] || r[j].num[0] == 'N' ? text_width(0, f * 0.8f, i == 5 || i == 6 ? "MB" : r[j].unit) : 0.0f) + (j ? inner : 0.0f);
        if (x > pad && x + gap + w + pad > max_w) { x = pad; y += line; }
        if (x > pad) x += gap;
        cx = x;
        base = y + f * 1.02f;
        if (name[0]) cx += text_at(c, 1, f * 0.88f, cx, base, name, rgb, 1.0f) + inner;
        if (!n) frame_graph(c, v, cx, y + f * 0.12f, x + w, y + f * 1.22f, fmaxf(f * 0.08f, 1.0f), s->color_fps);
        for (j = 0; j < n; j++) {
            if (j) cx += inner;
            if (i == 0) text_right(c, 1, f, cx + room[j], base, r[j].num, fps_color(s, v), 1.0f);
            else put(c, s, f, cx + room[j], base, r[j]);
            cx += room[j] + f * 0.22f + text_width(0, f * 0.8f, r[j].unit);
        }
        x += w;
        widest = fmaxf(widest, x);
    }
    *out_w = widest > 0.0f ? widest + pad : 0.0f;
    *out_h = widest > 0.0f ? y + line + pad * 0.45f : 0.0f;
}

static void layout(canvas* c, const perf_settings* s, const perf_values* v, float f, int max_w, float* w, float* h)
{
    if (s->layout == PERF_LAYOUT_COMPACT) compact(c, s, v, f, (float)max_w, w, h);
    else expanded(c, s, v, f, w, h);
}

float perf_panel_text_px(const perf_settings* s, int w, int h, float density)
{
    /* By height, so an ultrawide display gets the size of a 16:9 one; a narrow
     * window (4:3 or taller) goes by its width instead. */
    float px = fminf((float)h / 1080.0f, (float)w / 1440.0f) * 20.0f;
    const float most = (float)(h < w ? h : w) / 26.0f;   /* a whole panel always fits */
    if (px < 12.0f) px = 12.0f;
    if (density > 0.0f) px = fmaxf(px, density * 9.0f);
    px = fminf(px * s->scale, most);
    return px < 8.0f ? 8.0f : floorf(px * 2.0f + 0.5f) * 0.5f;
}

void perf_panel_measure(const perf_settings* s, const perf_values* v, float text_px, int max_w, int* out_w, int* out_h)
{
    canvas none = { NULL, 0, 0 };
    float w, h;
    layout(&none, s, v, text_px, max_w, &w, &h);
    *out_w = (int)ceilf(w);
    *out_h = (int)ceilf(h);
}

void perf_panel_draw(const perf_settings* s, const perf_values* v, float text_px, int max_w, uint8_t* rgba, int w, int h)
{
    canvas c = { rgba, w, h };
    float pw, ph;
    memset(rgba, 0, (size_t)w * (size_t)h * 4u);
    round_rect(&c, 0.0f, 0.0f, (float)w, (float)h, text_px * 0.38f, s->color_background, s->opacity);
    layout(&c, s, v, text_px, max_w, &pw, &ph);
}
