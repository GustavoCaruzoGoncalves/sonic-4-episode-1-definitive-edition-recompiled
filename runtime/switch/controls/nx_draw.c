#include "nx_draw.h"
#include <math.h>
#include <stddef.h>
static const nx_glyph* s_glyph;
static int s_glyphs;
void nx_draw_glyphs(const nx_glyph* sorted, int count) { s_glyph = sorted; __atomic_store_n(&s_glyphs, count, __ATOMIC_RELEASE); }
unsigned nx_utf8(const char** p)
{
    const unsigned char* c = (const unsigned char*)*p;
    unsigned v = *c++;
    int more = v >= 0xF0 ? 3 : v >= 0xE0 ? 2 : v >= 0xC0 ? 1 : 0;
    if (more) v &= 0x3Fu >> more;
    while (more-- && (*c & 0xC0) == 0x80) v = v << 6 | (*c++ & 0x3F);
    *p = (const char*)c;
    return v;
}
static const nx_glyph* find(unsigned code)
{
    int lo = 0, hi = __atomic_load_n(&s_glyphs, __ATOMIC_ACQUIRE) - 1;
    while (lo <= hi) {
        const int m = (lo + hi) / 2;
        if (s_glyph[m].code == code) return &s_glyph[m];
        if (s_glyph[m].code < code) lo = m + 1; else hi = m - 1;
    }
    return NULL;
}
static void piece(nx_draw* d, float x, float y, float w, float h, unsigned rgb, int a, int u, int v, int uw, int vh)
{
    if (d->count >= d->room || w <= 0 || h <= 0 || a <= 0) return;
    d->to[d->count++] = (nx_touch_sprite){ x + w / 2, y + h / 2, w, h, NX_TOUCH_PIECE, (uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, (uint8_t)a,
                                           (uint16_t)u, (uint16_t)v, (uint16_t)uw, (uint16_t)vh };
}
void nx_draw_box(nx_draw* d, nx_area b, float r, unsigned rgb, int a)
{
    enum { D = NX_TOUCH_DISC, U = NX_TOUCH_ICONS };
    r = fminf(r, fminf(b.w, b.h) / 2);
    if (r > 0 && b.w - 2 * r < 0.5f && b.h - 2 * r < 0.5f) { piece(d, b.x, b.y, b.w, b.h, rgb, a, U, 0, D, D); return; }
    for (int i = 0; i < 4 && r > 0; ++i) {
        const int right = i & 1, low = i >> 1;
        piece(d, right ? b.x + b.w - r : b.x, low ? b.y + b.h - r : b.y, r, r, rgb, a, U + right * D / 2, low * D / 2, D / 2, D / 2);
    }
    const int s = U + D / 2 - 2, t = D / 2 - 2;
    piece(d, b.x + r, b.y, b.w - 2 * r, b.h, rgb, a, s, t, 4, 4);
    if (r > 0) { piece(d, b.x, b.y + r, r, b.h - 2 * r, rgb, a, s, t, 4, 4); piece(d, b.x + b.w - r, b.y + r, r, b.h - 2 * r, rgb, a, s, t, 4, 4); }
}
float nx_draw_width(const char* t, float px)
{
    int x = 0;
    while (*t) { const nx_glyph* g = find(nx_utf8(&t)); if (g) x += g->advance; }
    return (float)x * px / NX_GLYPH_PX;
}
float nx_draw_text(nx_draw* d, const char* t, float x, float middle, float px, float limit, unsigned rgb)
{
    const float w = nx_draw_width(t, px);
    if (limit > 0 && w > limit) px *= limit / w;
    const float k = px / NX_GLYPH_PX, base = middle + px * 0.36f;
    while (*t) {
        const nx_glyph* g = find(nx_utf8(&t));
        if (!g) continue;
        piece(d, x + (float)g->left * k, base - (float)g->top * k, (float)g->w * k, (float)g->h * k, rgb, 255, g->u, g->v, g->w, g->h);
        x += (float)g->advance * k;
    }
    return x;
}
void nx_draw_centred(nx_draw* d, const char* t, nx_area b, float px, unsigned rgb)
{
    const float w = fminf(nx_draw_width(t, px), b.w - 4);
    nx_draw_text(d, t, b.x + (b.w - w) / 2, b.y + b.h / 2, px, b.w - 4, rgb);
}
