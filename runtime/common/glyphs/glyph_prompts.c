/* The icon pack, and the game's button pictures redrawn with it. See glyphs.h. */
#include "glyphs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "glyph_pack.inc"

enum { BODY_W = 328, BODY_H = 220 };            /* gen_controller_glyphs.py */
_Static_assert(GLYPH_PACK_SETS == GSET_COUNT && GLYPH_PACK_GLYPHS == GLYPH_COUNT && GLYPH_PACK_BODIES == GBODY_COUNT,
               "glyph_pack.inc is older than glyphs.h: run scripts/gen_controller_glyphs.py");

/* ---- the pack: QOI pixel streams ---- */
static void unpack(const uint8_t* p, uint8_t* out, int n)
{
    uint8_t seen[64][4], c[4] = { 0, 0, 0, 255 };
    memset(seen, 0, sizeof seen);
    for (int i = 0, run = 0; i < n; i++, out += 4) {
        if (run) run--;
        else {
            const uint8_t b = *p++;
            if (b == 0xFE) { memcpy(c, p, 3); p += 3; }
            else if (b == 0xFF) { memcpy(c, p, 4); p += 4; }
            else if (b >> 6 == 0) memcpy(c, seen[b], 4);
            else if (b >> 6 == 1) {
                c[0] = (uint8_t)(c[0] + (b >> 4 & 3) - 2);
                c[1] = (uint8_t)(c[1] + (b >> 2 & 3) - 2);
                c[2] = (uint8_t)(c[2] + (b & 3) - 2);
            } else if (b >> 6 == 2) {
                const int g = (b & 63) - 32, x = *p++;
                c[0] = (uint8_t)(c[0] + g + (x >> 4) - 8);
                c[1] = (uint8_t)(c[1] + g);
                c[2] = (uint8_t)(c[2] + g + (x & 15) - 8);
            } else run = b & 63;
            memcpy(seen[(c[0] * 3 + c[1] * 5 + c[2] * 7 + c[3] * 11) % 64], c, 4);
        }
        memcpy(out, c, 4);
    }
}

int glyph_icon(int set, int glyph, uint8_t* rgba)
{
    if (set < 0 || set >= GSET_COUNT || glyph < 0 || glyph >= GLYPH_COUNT || glyph_at[set][glyph] == 0xFFFFFFFFu) return 0;
    unpack(glyph_pack + glyph_at[set][glyph], rgba, GLYPH_CELL * GLYPH_CELL);
    return 1;
}

/* ---- drawing ---- */
typedef struct { uint8_t* px; int w, h; } image;

/* src over dst, both straight alpha. */
static void over(uint8_t* d, const float s[4])      /* s: premultiplied colour 0..255, alpha 0..1 */
{
    if (s[3] <= 0.002f) return;
    const float da = d[3] / 255.0f * (1.0f - s[3]), a = s[3] + da;
    for (int c = 0; c < 3; c++) {
        const float v = (s[c] + d[c] * da) / a + 0.5f;
        d[c] = (uint8_t)(v > 255.0f ? 255.0f : v);
    }
    d[3] = (uint8_t)(a * 255.0f + 0.5f);
}

/* Bilinear, premultiplied; outside is transparent. */
static void sample(const image* s, float x, float y, float out[4])
{
    x -= 0.5f; y -= 0.5f;
    const int x0 = (int)floorf(x), y0 = (int)floorf(y);
    const float fx = x - (float)x0, fy = y - (float)y0;
    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++) {
            const int u = x0 + i, v = y0 + j;
            if (u < 0 || v < 0 || u >= s->w || v >= s->h) continue;
            const uint8_t* p = s->px + 4 * (v * s->w + u);
            const float k = (i ? fx : 1 - fx) * (j ? fy : 1 - fy) * p[3] / 255.0f;
            out[0] += p[0] * k; out[1] += p[1] * k; out[2] += p[2] * k; out[3] += k;
        }
}

/* s with its middle at (cx, cy) of d, `scale` d pixels per s pixel, turned by `angle`. */
static void blit(image* d, const image* s, float cx, float cy, float scale, float angle)
{
    const float c = cosf(angle), n = sinf(angle), hw = s->w * scale / 2, hh = s->h * scale / 2;
    const float ex = fabsf(c) * hw + fabsf(n) * hh, ey = fabsf(n) * hw + fabsf(c) * hh;
    int x0 = (int)floorf(cx - ex), x1 = (int)ceilf(cx + ex), y0 = (int)floorf(cy - ey), y1 = (int)ceilf(cy + ey);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > d->w) x1 = d->w;
    if (y1 > d->h) y1 = d->h;
    int taps = (int)ceilf(1.0f / scale);
    taps = taps < 1 ? 1 : taps > 4 ? 4 : taps;
    const float step = 1.0f / (float)taps, share = step * step;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            float t[4] = { 0, 0, 0, 0 };
            for (int j = 0; j < taps; j++)
                for (int i = 0; i < taps; i++) {
                    const float px = (float)x + ((float)i + 0.5f) * step - cx, py = (float)y + ((float)j + 0.5f) * step - cy;
                    sample(s, (px * c + py * n) / scale + (float)s->w / 2, (py * c - px * n) / scale + (float)s->h / 2, t);
                }
            for (int k = 0; k < 4; k++) t[k] *= share;
            over(d->px + 4 * (y * d->w + x), t);
        }
}

/* What a game button is on the controller: one icon, or a few side by side, in a box of d. */
static void button(image* d, const glyph_view* v, int glyph, float x, float y, float w, float h)
{
    static uint8_t cell[GLYPH_CELL * GLYPH_CELL * 4];
    const image icon = { cell, GLYPH_CELL, GLYPH_CELL };
    int n = 0;
    while (n < 3 && v->map[glyph][n] != GLYPH_NONE) n++;
    if (!n) return;
    const float room = w / (float)n, size = room < h ? room : h;
    const float left = x + (w - size * (float)n) / 2;
    for (int i = 0; i < n; i++)
        if (glyph_icon(v->set, v->map[glyph][i], cell))
            blit(d, &icon, left + size * ((float)i + 0.5f), y + h / 2, size / GLYPH_CELL, 0);
}

/* ---- the two controller pictures ----
 * Drawn from our own outlines with the buttons of the set on them, at the places the original has
 * its own: the game lays its marks over them. In pixels of the outline. */
enum { UPPER_X = 68, UPPER_Y = 108, LOWER_X = 120, LOWER_Y = 162, RLOWER_X = 208, FACE_X = 260, FACE_Y = 108, FACE_OFF = 28 };

static int body_has_dpad_up(int body) { return body == GBODY_PS || body == GBODY_PHONE; }

static int controller(image* out, const glyph_view* v, int k)
{
    out->w = BODY_W * k; out->h = BODY_H * k;
    out->px = calloc((size_t)out->w * (size_t)out->h, 4);
    uint8_t* shape = malloc(BODY_W * BODY_H * 4);
    if (!out->px || !shape) { free(out->px); free(shape); out->px = NULL; return 0; }
    unpack(glyph_pack + body_at[v->body], shape, BODY_W * BODY_H);
    const image b = { shape, BODY_W, BODY_H };
    blit(out, &b, (float)out->w / 2, (float)out->h / 2, (float)k, 0);
    free(shape);
    const float s = (float)k;
#define PUT(g, cx, cy, r) button(out, v, g, ((cx) - (r)) * s, ((cy) - (r)) * s, 2 * (r) * s, 2 * (r) * s)
    const int up = body_has_dpad_up(v->body), single = v->body == GBODY_JOYCON, keys = v->body == GBODY_KEYBOARD;
    if (keys) PUT(GLYPH_DPAD, UPPER_X, UPPER_Y, 34);
    else if (single) PUT(GLYPH_STICK, UPPER_X, UPPER_Y, 32);
    else {
        PUT(up ? GLYPH_DPAD : GLYPH_STICK, UPPER_X, UPPER_Y, 30);
        PUT(up ? GLYPH_STICK : GLYPH_DPAD, LOWER_X, LOWER_Y, 25);
        if (v->body != GBODY_PHONE) PUT(GLYPH_RSTICK, RLOWER_X, LOWER_Y, 25);
    }
    PUT(GLYPH_NORTH, FACE_X, FACE_Y - FACE_OFF, 14);
    PUT(GLYPH_SOUTH, FACE_X, FACE_Y + FACE_OFF, 14);
    PUT(GLYPH_WEST, FACE_X - FACE_OFF, FACE_Y, 14);
    PUT(GLYPH_EAST, FACE_X + FACE_OFF, FACE_Y, 14);
    PUT(GLYPH_START, 194, FACE_Y, 13);
    if (v->body != GBODY_PHONE) {
        PUT(GLYPH_SELECT, 135, FACE_Y, 13);
        PUT(GLYPH_L1, 64, 45, 15);
        PUT(GLYPH_R1, 264, 45, 15);
        if (!single) {
            PUT(GLYPH_L2, 64, 15, 15);
            PUT(GLYPH_R2, 264, 15, 15);
        }
    }
#undef PUT
    return 1;
}

/* A band of `half` around distance 0, faded over about a pixel. */
static float band(float dist, float half) { const float a = half + 0.5f - dist; return a < 0 ? 0 : a > 1 ? 1 : a; }

static void mark(image* d, float x0, float y0, float x1, float y1, float ring, float k)
{
    /* A yellow line (ring == 0) from one point to the other, or a white ring that glows round
     * the first point. As the original draws them. */
    const float reach = ring > 0 ? ring + 9 * k : 3 * k;
    const float ax = fminf(x0, x1) - reach, bx = fmaxf(x0, x1) + reach, ay = fminf(y0, y1) - reach, by = fmaxf(y0, y1) + reach;
    const float dx = x1 - x0, dy = y1 - y0, len = dx * dx + dy * dy;
    for (int y = ay < 0 ? 0 : (int)ay; y < d->h && (float)y < by; y++)
        for (int x = ax < 0 ? 0 : (int)ax; x < d->w && (float)x < bx; x++) {
            const float px = (float)x + .5f - x0, py = (float)y + .5f - y0;
            float a, col[4];
            if (ring > 0) {
                const float r = sqrtf(px * px + py * py), off = fabsf(r - ring);
                a = off < 8 * k ? (1 - off / (8 * k)) * .8f : 0;
                col[0] = 255 * a; col[1] = 214 * a; col[2] = 0; col[3] = a;
                over(d->px + 4 * (y * d->w + x), col);
                a = band(off, 1.1f * k);
                col[0] = col[1] = col[2] = 255 * a; col[3] = a;
            } else {
                float t = len > 0 ? (px * dx + py * dy) / len : 0;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                a = band(hypotf(px - t * dx, py - t * dy), .9f * k);
                col[0] = 255 * a; col[1] = 208 * a; col[2] = 0; col[3] = a;
            }
            over(d->px + 4 * (y * d->w + x), col);
        }
}

static void clear(image* d, int x, int y, int w, int h)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < d->h; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < d->w; i++) memset(d->px + 4 * (j * d->w + i), 0, 4);
}

/* ---- the table ---- */
typedef struct { uint8_t glyph; int16_t x, y, w, h; } rect;
enum { KIND_RECTS, KIND_PAD, KIND_PAD_SMALL, KIND_TILT };
typedef struct { uint64_t key; uint16_t w, h; uint8_t retail, kind, n; rect r[8]; } prompt;
enum { MAX_PROMPTS = 256 };
static prompt prompts[MAX_PROMPTS + 1];         /* 0 is "none" */
static int n_prompts;

static const char builtin[] =
#include "prompts.inc"
;

static int glyph_from_name(const char* s)
{
    static const char* const names[GLYPH_COUNT] = {
        "south", "east", "west", "north", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select", "dpad", "up", "down", "left",
        "right", "leftright", "stick", "stickdown", "rstick", "rstickdown", "sl", "sr",
    };
    for (int i = 0; i < GLYPH_COUNT; i++) if (!strcmp(names[i], s)) return i;
    return -1;
}

static int add(const char* line)
{
    prompt p;
    unsigned long long key;
    char flag, kind[16], name[16];
    unsigned w, h;
    int at = 0, used, x, y, rw, rh;
    memset(&p, 0, sizeof p);
    if (sscanf(line, "%16llx %c %u %u %15s%n", &key, &flag, &w, &h, kind, &at) != 5 || !glyph_prompt_size(w, h)) return 0;
    p.key = key; p.w = (uint16_t)w; p.h = (uint16_t)h; p.retail = flag == 'o';
    if (!strcmp(kind, "pad")) p.kind = KIND_PAD;
    else if (!strcmp(kind, "padsmall")) p.kind = KIND_PAD_SMALL;
    else if (!strcmp(kind, "tilt")) p.kind = KIND_TILT;
    else if (strcmp(kind, "rects")) return 0;
    while (p.kind == KIND_RECTS && p.n < 8 && sscanf(line + at, " %15s %d %d %d %d%n", name, &x, &y, &rw, &rh, &used) == 5) {
        const int g = glyph_from_name(name);
        if (g < 0 || rw < 1 || rh < 1 || rw > 512 || rh > 512 || x < -64 || y < -64 || x > 512 || y > 512) return 0;
        p.r[p.n++] = (rect){ (uint8_t)g, (int16_t)x, (int16_t)y, (int16_t)rw, (int16_t)rh };
        at += used;
    }
    if (p.kind == KIND_RECTS && !p.n) return 0;
    for (int i = 1; i <= n_prompts; i++) if (prompts[i].key == p.key) { prompts[i] = p; return 1; }
    if (n_prompts == MAX_PROMPTS) return 0;
    prompts[++n_prompts] = p;
    return 1;
}

static void load_builtin(void)
{
    static int done;
    if (done) return;
    done = 1;
    char line[512];
    for (const char* p = builtin; *p;) {
        const char* e = strchr(p, '\n');
        const size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n < sizeof line) { memcpy(line, p, n); line[n] = 0; add(line); }
        p += n + (e != NULL);
    }
}

int glyph_prompts_load(const char* path)
{
    load_builtin();
    FILE* f = path ? fopen(path, "r") : NULL;
    int n = 0;
    char line[512];
    while (f && fgets(line, sizeof line, f)) n += add(line);
    if (f) fclose(f);
    return n;
}

int glyph_prompt_size(uint32_t w, uint32_t h)
{
    switch (w << 16 | h) {
    case 32u << 16 | 32: case 32u << 16 | 64: case 64u << 16 | 32: case 128u << 16 | 32:
    case 256u << 16 | 256: case 512u << 16 | 256: case 512u << 16 | 128: case 512u << 16 | 512: return 1;
    default: return 0;
    }
}

static uint32_t swizzle(const uint8_t* p, const uint8_t sel[4])
{
    const uint8_t v[6] = { p[0], p[1], p[2], p[3], 255, 0 };
#define LANE(i) (uint32_t)v[sel[i] < 5 ? sel[i] : 5]
    return LANE(1) | LANE(2) << 8 | LANE(3) << 16 | LANE(0) << 24;
#undef LANE
}

int glyph_prompt_match(const uint8_t* px, uint32_t row_bytes, uint32_t w, uint32_t h, int bc3, const uint8_t sel[4])
{
    uint64_t key = 0xcbf29ce484222325ull;
    load_builtin();
    const uint32_t rows = bc3 ? (h + 3) / 4 : h, words = bc3 ? (w + 3) / 4 * 4 : w;
    for (uint32_t y = 0; y < rows; y++) {
        const uint8_t* p = px + (size_t)y * row_bytes;
        for (uint32_t x = 0; x < words; x++, p += 4) {
            const uint32_t v = bc3 ? (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24 : swizzle(p, sel);
            key = (key ^ v) * 0x100000001b3ull;
        }
    }
    for (int i = 1; i <= n_prompts; i++)
        if (prompts[i].key == key && prompts[i].w == w && prompts[i].h == h) return i;
    return 0;
}

int glyph_prompt_shoulders(int id)
{
    if (id < 1 || id > n_prompts) return 0;
    for (int i = 0; i < prompts[id].n; i++)
        if (prompts[id].r[i].glyph == GLYPH_L1 || prompts[id].r[i].glyph == GLYPH_R1) return 1;
    return 0;
}

static void bc3_block(const uint8_t* b, uint8_t out[16][4])
{
    uint8_t a[8] = { b[0], b[1] };
    uint64_t bits = 0;
    uint8_t c[4][4];
    for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
    for (int i = 1; i < 7; i++)
        a[i + 1] = a[0] > a[1] ? (uint8_t)(((7 - i) * a[0] + i * a[1] + 3) / 7) : i < 5 ? (uint8_t)(((5 - i) * a[0] + i * a[1] + 2) / 5) : i == 5 ? 0 : 255;
    for (int i = 0; i < 2; i++) {
        const int v = b[8 + 2 * i] | b[9 + 2 * i] << 8, r = v >> 11, g = v >> 5 & 63, l = v & 31;
        c[i][0] = (uint8_t)(r << 3 | r >> 2); c[i][1] = (uint8_t)(g << 2 | g >> 4); c[i][2] = (uint8_t)(l << 3 | l >> 2);
    }
    for (int k = 0; k < 3; k++) {
        c[2][k] = (uint8_t)((2 * c[0][k] + c[1][k] + 1) / 3);
        c[3][k] = (uint8_t)((c[0][k] + 2 * c[1][k] + 1) / 3);
    }
    const uint32_t idx = (uint32_t)b[12] | (uint32_t)b[13] << 8 | (uint32_t)b[14] << 16 | (uint32_t)b[15] << 24;
    for (int i = 0; i < 16; i++) {
        memcpy(out[i], c[idx >> (2 * i) & 3], 3);
        out[i][3] = a[bits >> (3 * i) & 7];
    }
}

/* k times as large, interpolated the way the sampler would have. */
static void enlarge(image* d, const uint32_t* s, int w, int h, int k)
{
    for (int y = 0; y < d->h; y++) {
        const int v = 2 * y + 1 - k, y0 = v < 0 ? -1 : v / (2 * k), fy = v - y0 * 2 * k;
        const uint32_t* a = s + (y0 < 0 ? 0 : y0) * w;
        const uint32_t* b = s + (y0 + 1 < h ? y0 + 1 : h - 1) * w;
        for (int x = 0; x < d->w; x++) {
            const int u = 2 * x + 1 - k, x0 = u < 0 ? -1 : u / (2 * k), fx = u - x0 * 2 * k;
            const int l = x0 < 0 ? 0 : x0, r = x0 + 1 < w ? x0 + 1 : w - 1;
            const uint32_t p[4] = { a[l], a[r], b[l], b[r] };
            uint8_t* o = d->px + 4 * (y * d->w + x);
            if (p[0] == p[1] && p[0] == p[2] && p[0] == p[3]) { memcpy(o, p, 4); continue; }
            const int q = 2 * k, f[4] = { (q - fx) * (q - fy), fx * (q - fy), (q - fx) * fy, fx * fy };
            for (int c = 0; c < 4; c++) {
                int t = q * q / 2;
                for (int i = 0; i < 4; i++) t += (int)(p[i] >> (8 * c) & 255) * f[i];
                o[c] = (uint8_t)(t / (q * q));
            }
        }
    }
}

/* The original's yellow arrows, which stay. */
static int is_arrow(uint32_t p) { return (p >> 24) > 40 && (p & 255) > 170 && (p >> 8 & 255) > 95 && (p >> 16 & 255) < 110; }

int glyph_prompt_draw(int id, const uint8_t* px, uint32_t row_bytes, uint32_t w, uint32_t h, int bc3, const uint8_t sel[4],
                      const uint8_t** out, uint32_t* ow, uint32_t* oh)
{
    static uint8_t* result;
    static size_t capacity;
    glyph_view v;
    if (id < 1 || id > n_prompts) return 0;
    const prompt* p = &prompts[id];
    glyph_current(&v);
    /* The game's own art is the PlayStation 3's: nothing beats it at being that. */
    if (v.set == GSET_PS3 && p->retail && !v.remapped) return 0;

    /* Small ones are shown larger than they are; twice is enough for the rest, and on a
     * 720p handheld for all of them. */
#ifdef __SWITCH__
    const int k = 2;
#else
    const int k = w < 256 ? 3 : 2;
#endif
    image d = { NULL, (int)w * k, (int)h * k };
    const size_t bytes = (size_t)d.w * (size_t)d.h * 4;
    if (capacity < bytes) {
        uint8_t* n = realloc(result, bytes);
        if (!n) return 0;
        result = n;
        capacity = bytes;
    }
    d.px = result;
    uint32_t* src = malloc((size_t)w * h * 4);
    if (!src) return 0;
    if (bc3) {
        for (uint32_t y = 0; y < h; y += 4)
            for (uint32_t x = 0; x < w; x += 4) {
                uint8_t block[16][4];
                bc3_block(px + (size_t)(y / 4) * row_bytes + (size_t)(x / 4) * 16, block);
                for (uint32_t i = 0; i < 16; i++) src[(y + i / 4) * w + x + i % 4] = swizzle(block[i], sel);
            }
    } else {
        for (uint32_t y = 0; y < h; y++)
            for (uint32_t x = 0; x < w; x++) src[y * w + x] = swizzle(px + (size_t)y * row_bytes + 4 * (size_t)x, sel);
    }

    int ok = 1;
    const float s = (float)k;
    if (p->kind == KIND_RECTS) {
        for (int i = 0; i < p->n; i++)
            for (int y = p->r[i].y < 0 ? 0 : p->r[i].y; y < p->r[i].y + p->r[i].h && y < (int)h; y++)
                for (int x = p->r[i].x < 0 ? 0 : p->r[i].x; x < p->r[i].x + p->r[i].w && x < (int)w; x++) src[y * (int)w + x] = 0;
        enlarge(&d, src, (int)w, (int)h, k);
        for (int i = 0; i < p->n; i++) button(&d, &v, p->r[i].glyph, p->r[i].x * s, p->r[i].y * s, p->r[i].w * s, p->r[i].h * s);
    } else {
        image pad;
        ok = controller(&pad, &v, k);
        if (ok && p->kind == KIND_PAD) {
            enlarge(&d, src, (int)w, (int)h, k);
            clear(&d, 0, 0, 345 * k, 218 * k);
            enum { X = 8 };
            blit(&d, &pad, (X + BODY_W / 2) * s, BODY_H / 2 * s, 1, 0);
            /* The lines go on below the controller: ours replace them whole, so they meet. */
            clear(&d, 0, 218 * k, 100 * k, 45 * k);
            clear(&d, 200 * k, 218 * k, 100 * k, 42 * k);
            const int lower = v.body != GBODY_JOYCON && v.body != GBODY_KEYBOARD;
            mark(&d, 70 * s, 142 * s, 3 * s, 266 * s, 0, s);
            if (lower) mark(&d, 115 * s, 184 * s, 3 * s, 266 * s, 0, s);
            mark(&d, 292 * s, 123 * s, 231 * s, 262 * s, 0, s);
            mark(&d, 264 * s, 151 * s, 231 * s, 262 * s, 0, s);
            mark(&d, (X + UPPER_X) * s, UPPER_Y * s, (X + UPPER_X) * s, UPPER_Y * s, 32 * s, s);
            if (lower) mark(&d, (X + LOWER_X) * s, LOWER_Y * s, (X + LOWER_X) * s, LOWER_Y * s, 26 * s, s);
            mark(&d, (X + FACE_X) * s, (FACE_Y + FACE_OFF) * s, (X + FACE_X) * s, (FACE_Y + FACE_OFF) * s, 14.5f * s, s);
            mark(&d, (X + FACE_X + FACE_OFF) * s, FACE_Y * s, (X + FACE_X + FACE_OFF) * s, FACE_Y * s, 14.5f * s, s);
        } else if (ok && p->kind == KIND_PAD_SMALL) {
            enlarge(&d, src, (int)w, (int)h, k);
            clear(&d, 0, 0, 256 * k, 175 * k);
            /* The big picture's (8, 0) .. in this one's pixels. */
            blit(&d, &pad, ((8 + BODY_W / 2) - 12) * 0.784f * s, BODY_H / 2 * 0.795f * s, 0.784f, 0);
        } else if (ok) {
            for (uint32_t i = 0; i < w * h; i++) if (!is_arrow(src[i])) src[i] &= 0x00FFFFFFu;
            image arrows = { calloc(bytes, 1), d.w, d.h };
            ok = arrows.px != NULL;
            if (ok) {
                memset(d.px, 0, bytes);
                enlarge(&arrows, src, (int)w, (int)h, k);
                blit(&d, &pad, 128 * s, 46 * s, 0.37f, -0.22f);
                blit(&d, &pad, 128 * s, 174 * s, 0.37f, 0.22f);
                blit(&d, &arrows, d.w / 2.0f, d.h / 2.0f, 1, 0);
            }
            free(arrows.px);
        }
        free(pad.px);
    }
    free(src);
    *out = d.px; *ow = (uint32_t)d.w; *oh = (uint32_t)d.h;
    return ok;
}
