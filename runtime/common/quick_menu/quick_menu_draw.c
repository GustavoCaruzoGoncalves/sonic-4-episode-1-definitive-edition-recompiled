/* quick_menu_draw.c -- the menu on a PC, as one picture over the game. The launcher writes the
 * texts (launcher/src/quick_menu.rs), drawn with the letters of the game's own menus:
 *   "S4QM", number of texts, then each: width and height (16 bits), RGBA. Little endian.
 * SONIC4_QUICK_MENU names the file. */
#include "quick_menu.h"
#include "perf_overlay.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

/* The order in the file. A row has two: not chosen, chosen. */
enum { TITLE, NOTE, ROWS, CONTINUE = ROWS, SHOW = ROWS + 2, HIDE = ROWS + 4, LAUNCHER = ROWS + 6, TEXTS = ROWS + 8 };
typedef struct { int w, h; const uint8_t* px; } text;
static text s_text[TEXTS];
static int s_state;                     /* 0 not looked, 1 there, -1 none */

static uint8_t* read_file(const char* path, size_t* size)
{
#ifdef _WIN32
    wchar_t wide[1024];
    FILE* f = MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, 1024) ? _wfopen(wide, L"rb") : NULL;
#else
    FILE* f = fopen(path, "rb");
#endif
    uint8_t* out = NULL;
    long n;
    if (!f) return NULL;
    if (!fseek(f, 0, SEEK_END) && (n = ftell(f)) > 8 && n < 64 << 20 && !fseek(f, 0, SEEK_SET) && (out = malloc((size_t)n)) != NULL) {
        *size = fread(out, 1, (size_t)n, f);
        if (*size != (size_t)n) { free(out); out = NULL; }
    }
    fclose(f);
    return out;
}

void quick_menu_start(void)
{
    static const int items[] = { QM_CONTINUE, QM_OVERLAY, QM_LAUNCHER };
    const char* path = getenv("SONIC4_QUICK_MENU");
    size_t size = 0, at = 8;
    uint8_t* b;
    if (s_state) return;
    s_state = -1;
    if (getenv("PS3RECOMP_AUTO_BENCH")) return;     /* Esc ends a measurement */
    if (!path || !*path || !(b = read_file(path, &size))) return;
    if (memcmp(b, "S4QM", 4) || b[4] != TEXTS) { free(b); return; }
    for (int i = 0; i < TEXTS; i++) {
        text* t = &s_text[i];
        if (at + 4 > size) { free(b); return; }
        t->w = b[at] | b[at + 1] << 8;
        t->h = b[at + 2] | b[at + 3] << 8;
        t->px = b + at + 4;
        at += 4 + (size_t)t->w * (size_t)t->h * 4;
        if (!t->w || !t->h || at > size) { free(b); return; }
    }
    s_state = 1;                        /* the texts stay for as long as the game */
    quick_menu_set(items, 3);
}

int quick_menu_escape(void)
{
    quick_menu_start();
    return s_state > 0 && quick_menu_toggle();
}

static struct { uint8_t* px; int w, h; } s_page;

static void dot(int x, int y, const float c[4])          /* c: premultiplied, 0-255 */
{
    uint8_t* p = s_page.px + ((size_t)y * (size_t)s_page.w + (size_t)x) * 4;
    const float under = 1.0f - c[3] / 255.0f;
    for (int i = 0; i < 4; i++) p[i] = (uint8_t)(c[i] + p[i] * under + 0.5f);
}
/* A box with round corners, from one colour above to another below. */
static void box(float x, float y, float w, float h, float r, unsigned top, unsigned low, float alpha)
{
    for (int py = (int)y; py < (int)ceilf(y + h) && py < s_page.h; py++) for (int px = (int)x; px < (int)ceilf(x + w) && px < s_page.w; px++) {
        const float cx = (float)px + 0.5f - x, cy = (float)py + 0.5f - y, k = cy / h;
        const float dx = fmaxf(fmaxf(r - cx, cx - (w - r)), 0), dy = fmaxf(fmaxf(r - cy, cy - (h - r)), 0);
        const float inside = fminf(fmaxf(r - sqrtf(dx * dx + dy * dy) + 0.5f, 0), 1) * alpha;
        float c[4];
        if (inside <= 0 || px < 0 || py < 0) continue;
        for (int i = 0; i < 3; i++) {
            const float a = (float)(top >> (16 - 8 * i) & 255), b = (float)(low >> (16 - 8 * i) & 255);
            c[i] = (a + (b - a) * k) * inside;
        }
        c[3] = 255.0f * inside;
        dot(px, py, c);
    }
}
static void put_text(const text* t, float x, float middle, float k)
{
    const int w = (int)((float)t->w * k), h = (int)((float)t->h * k), left = (int)x, top = (int)(middle - (float)h / 2);
    for (int y = 0; y < h; y++) for (int px = 0; px < w; px++) {
        const float u = fmaxf(((float)px + 0.5f) / k - 0.5f, 0), v = fmaxf(((float)y + 0.5f) / k - 0.5f, 0);
        const int u0 = (int)u, v0 = (int)v;
        float c[4] = { 0, 0, 0, 0 };
        if (left + px < 0 || top + y < 0 || left + px >= s_page.w || top + y >= s_page.h) continue;
        for (int i = 0; i < 4; i++) {
            const int a = u0 + (i & 1), b = v0 + (i >> 1);
            const float part = ((i & 1) ? u - (float)u0 : 1 - (u - (float)u0)) * ((i >> 1) ? v - (float)v0 : 1 - (v - (float)v0));
            const uint8_t* p;
            if (a >= t->w || b >= t->h) continue;
            p = t->px + ((size_t)b * (size_t)t->w + (size_t)a) * 4;
            for (int j = 0; j < 3; j++) c[j] += (float)p[j] * (float)p[3] / 255.0f * part;
            c[3] += (float)p[3] * part;
        }
        if (c[3] > 0) dot(left + px, top + y, c);
    }
}

static int text_of(int item)
{
    return item == QM_LAUNCHER ? LAUNCHER : item == QM_OVERLAY ? (perf_overlay_enabled() ? HIDE : SHOW) : CONTINUE;
}

int quick_menu_draw(int width, int height, quick_menu_picture* out)
{
    static struct { int row, overlay, w, h; } was;
    static quick_menu_picture pic = { .version = 0x80000000u };     /* never one of the overlay's */
    const int row = quick_menu_row(), overlay = perf_overlay_enabled(), rows = quick_menu_count();
    float k = (float)height / 1080.0f, wide = 0;
    if (s_state <= 0 || !quick_menu_is_open() || width <= 0 || height <= 0) return 0;
    if (pic.rgba && was.row == row && was.overlay == overlay && was.w == width && was.h == height) { *out = pic; return 1; }
    for (int i = 0; i < TEXTS; i++) wide = fmaxf(wide, (float)s_text[i].w);
    wide += 2 * 70;
    if (wide * k > (float)width * 0.94f) k = (float)width * 0.94f / wide;
    const float line = 84 * k, head = 100 * k, foot = 74 * k, w = wide * k, h = head + line * (float)rows + foot;
    const int pw = (int)ceilf(w), ph = (int)ceilf(h);
    if (pw > width || ph > height) return 0;
    if (pw != s_page.w || ph != s_page.h) {
        uint8_t* px = realloc(s_page.px, (size_t)pw * (size_t)ph * 4);
        if (!px) return 0;
        s_page.px = px; s_page.w = pw; s_page.h = ph;
    }
    memset(s_page.px, 0, (size_t)pw * (size_t)ph * 4);
    box(0, 0, w, h, 26 * k, 0xBFE0FF, 0x3C7FD8, 0.95f);
    box(3 * k, 3 * k, w - 6 * k, h - 6 * k, 23 * k, 0x0C3A86, 0x04163A, 1.0f);
    put_text(&s_text[TITLE], 40 * k, head * 0.52f, k);
    for (int i = 0; i < rows; i++) {
        const float y = head + line * (float)i;
        const text* t = &s_text[text_of(quick_menu_item(i)) + (i == row)];
        if (i == row) box(24 * k, y + 4 * k, w - 48 * k, line - 8 * k, 16 * k, 0x2F86FF, 0x0F49C8, 1.0f);
        put_text(t, (w - (float)t->w * k) / 2, y + line / 2, k);
    }
    put_text(&s_text[NOTE], (w - (float)s_text[NOTE].w * k) / 2, h - foot * 0.55f, k);
    was.row = row; was.overlay = overlay; was.w = width; was.h = height;
    pic.rgba = s_page.px; pic.w = pw; pic.h = ph;
    pic.x = (width - pw) / 2; pic.y = (height - ph) / 2;
    pic.version = 0x80000000u | (pic.version + 1);
    *out = pic;
    return 1;
}
