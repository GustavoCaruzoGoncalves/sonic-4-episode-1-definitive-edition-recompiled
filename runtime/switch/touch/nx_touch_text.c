#include "nx_touch_text.h"
#include <ctype.h>
#include <math.h>
#include <string.h>
#include <ft2build.h>
#include FT_FREETYPE_H
#include "nx_touch_strings.h"
#include "nx_draw.h"
#include "pad_text.h"

static FT_Face s_face[6];
static int s_faces;
static int same(const char* a, const char* b, int whole)
{
    for (;; ++a, ++b) {
        const char x = *a == '_' ? '-' : (char)tolower((unsigned char)*a), y = *b == '_' ? '-' : (char)tolower((unsigned char)*b);
        if (!whole && (!x || x == '-') && (!y || y == '-')) return 1;
        if (x != y) return 0;
        if (!x) return 1;
    }
}
static const char* const* texts(const char* language)
{
    const int n = (int)(sizeof STRINGS / sizeof *STRINGS);
    if (language) for (int whole = 1; whole >= 0; --whole) for (int i = 0; i < n; ++i) if (same(STRINGS[i].code, language, whole)) return STRINGS[i].text;
    for (int i = 0; i < n; ++i) if (!strcmp(STRINGS[i].code, "en")) return STRINGS[i].text;
    return STRINGS[0].text;
}
static unsigned next(const char** p)
{
    const unsigned char* c = (const unsigned char*)*p;
    unsigned v = *c++;
    int more = v >= 0xF0 ? 3 : v >= 0xE0 ? 2 : v >= 0xC0 ? 1 : 0;
    if (more) v &= 0x3Fu >> more;
    while (more-- && (*c & 0xC0) == 0x80) v = v << 6 | (*c++ & 0x3F);
    *p = (const char*)c;
    return v;
}
static FT_GlyphSlot glyph(unsigned c, int px)
{
    for (int i = 0; i < s_faces; ++i) {
        const FT_UInt g = FT_Get_Char_Index(s_face[i], c);
        if (!g && i + 1 < s_faces) continue;
        const FT_UInt use = g ? g : FT_Get_Char_Index(s_face[0], '?');
        FT_Face f = g ? s_face[i] : s_face[0];
        FT_Set_Pixel_Sizes(f, 0, (FT_UInt)px);
        return FT_Load_Glyph(f, use, FT_LOAD_RENDER) ? NULL : f->glyph;
    }
    return NULL;
}
static int width(const char* t, const char* end, int px)
{
    int x = 0;
    while (t < end) { FT_GlyphSlot g = glyph(next(&t), px); if (g) x += (int)(g->advance.x >> 6); }
    return x;
}
static int s_x, s_y, s_row;
static int write_text(uint8_t* rg, nx_touch_label* l, const char* t, int px, int limit)
{
    /* Lines: at spaces, or anywhere in scripts without them. */
    const char* line[8]; const char* stop[8];
    int n = 0, w = 0;
    const char* at = t;
    while (*at && n < 8) {
        const char *p = at, *cut = NULL;
        while (*p && *p != '\n') {
            const char* q = p;
            const unsigned c = next(&q);
            if (width(at, q, px) > limit) break;
            if (*q == ' ' || !*q || *q == '\n' || c >= 0x2E80) cut = q;
            p = q;
        }
        if (!cut) cut = p > at ? p : p + 1;
        line[n] = at; stop[n] = cut;
        const int now = width(at, cut, px);
        if (now > w) w = now;
        ++n;
        at = cut;
        while (*at == ' ' || *at == '\n') ++at;
    }
    const int high = px * 13 / 10, h = high * (n ? n : 1) + 2;
    w += 2;
    if (s_x + w + 2 > NX_TOUCH_ATLAS_W) { s_x = 0; s_y += s_row + 2; s_row = 0; }
    if (s_y + h > NX_TOUCH_TEXT_H || w > NX_TOUCH_ATLAS_W) return 0;
    *l = (nx_touch_label){ (uint16_t)s_x, (uint16_t)s_y, (uint16_t)w, (uint16_t)h };
    for (int i = 0; i < n; ++i) {
        int x = s_x + 1;
        for (const char* p = line[i]; p < stop[i];) {
            FT_GlyphSlot g = glyph(next(&p), px);
            if (!g) continue;
            for (unsigned r = 0; r < g->bitmap.rows; ++r) for (unsigned c = 0; c < g->bitmap.width; ++c) {
                const int gx = x + g->bitmap_left + (int)c, gy = s_y + high * i + px - g->bitmap_top + (int)r;
                if (gx < s_x || gx >= s_x + w || gy < s_y || gy >= s_y + h) continue;
                uint8_t* d = rg + ((size_t)gy * NX_TOUCH_ATLAS_W + (size_t)gx) * 2;
                const uint8_t v = g->bitmap.buffer[(int)r * g->bitmap.pitch + (int)c];
                if (v > d[1]) d[0] = d[1] = v;
            }
            x += (int)(g->advance.x >> 6);
        }
    }
    s_x += w + 2;
    if (h > s_row) s_row = h;
    return 1;
}
/* Every letter the controller options need, once, sorted. */
static nx_glyph s_letter[NX_GLYPH_ROOM];
static int s_letters;
static int letters(uint8_t* rg)
{
    int x = 0, y = NX_TOUCH_TEXT_H, row = 0;
    s_letters = 0;
    for (int i = -2; i < T_COUNT; ++i) {
        static char ascii[96];
        for (int k = 0; k < 95; ++k) ascii[k] = (char)(32 + k);
        for (const char* t = i == -2 ? ascii : i == -1 ? "←↑→↓×" : pad_text[i]; *t;) {
            const unsigned c = nx_utf8(&t);
            int at = 0;
            while (at < s_letters && s_letter[at].code < c) ++at;
            if (at < s_letters && s_letter[at].code == c) continue;
            if (s_letters == NX_GLYPH_ROOM) return 0;
            FT_GlyphSlot g = glyph(c, NX_GLYPH_PX);
            if (!g) continue;
            const int w = (int)g->bitmap.width, h = (int)g->bitmap.rows;
            if (x + w + 2 > NX_TOUCH_ATLAS_W) { x = 0; y += row + 2; row = 0; }
            if (y + h + 2 > NX_TOUCH_ATLAS_H) return 0;
            for (int r = 0; r < h; ++r) for (int k = 0; k < w; ++k) {
                uint8_t* d = rg + ((size_t)(y + 1 + r) * NX_TOUCH_ATLAS_W + (size_t)(x + 1 + k)) * 2;
                d[0] = d[1] = g->bitmap.buffer[r * g->bitmap.pitch + k];
            }
            memmove(&s_letter[at + 1], &s_letter[at], (size_t)(s_letters - at) * sizeof *s_letter);
            s_letter[at] = (nx_glyph){ c, (uint16_t)(x + 1), (uint16_t)(y + 1), (uint16_t)w, (uint16_t)h, (short)g->bitmap_left, (short)g->bitmap_top, (short)(g->advance.x >> 6) };
            ++s_letters;
            x += w + 2;
            if (h > row) row = h;
        }
    }
    nx_draw_glyphs(s_letter, s_letters);
    return 1;
}
int nx_touch_text(uint8_t* rg, nx_touch_label labels[NX_L_ROOM], const char* language, const nx_font* fonts, int count)
{
    enum { D = NX_TOUCH_DISC };
    FT_Library lib;
    for (int y = 0; y < D; ++y) for (int x = 0; x < D; ++x) {
        const float d = hypotf((float)x + 0.5f - D / 2, (float)y + 0.5f - D / 2), a = D / 2 - d;
        uint8_t* p = rg + ((size_t)y * NX_TOUCH_ATLAS_W + NX_TOUCH_ICONS + (size_t)x) * 2;
        p[0] = p[1] = (uint8_t)(a <= 0 ? 0 : a >= 1 ? 255 : a * 255);
    }
    if (FT_Init_FreeType(&lib)) return 0;
    s_faces = 0;
    for (int i = 0; i < count && s_faces < 6; ++i) if (fonts[i].data && !FT_New_Memory_Face(lib, fonts[i].data, (FT_Long)fonts[i].size, 0, &s_face[s_faces])) ++s_faces;
    const char* const* t = texts(language);
    int ok = s_faces > 0;
    s_x = 0; s_y = NX_TOUCH_ICONS; s_row = 0;
    for (int i = 0; ok && i < NX_L_TEXTS; ++i) ok = write_text(rg, &labels[i], t[i], i == NX_L_TITLE ? 28 : i == NX_L_HINT ? 17 : i == NX_L_LAYOUT || (i >= NX_L_ALL && i <= NX_L_ONE_END) ? 19 : 21, 575);
    static const char* const more[] = { "HUD", "DONE", "<", ">", "L", "R", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9" };
    for (int i = NX_L_HUD; ok && i < NX_L_COUNT; ++i) ok = write_text(rg, &labels[i], more[i - NX_L_HUD], i >= NX_L_DIGIT ? 19 : i <= NX_L_HUD_DONE ? 20 : i >= NX_L_L1 ? 40 : 24, 575);
    pad_text_language(language);
    ok = ok && write_text(rg, &labels[NX_L_PADS], pad_text[T_TOUCH_BUTTON], 21, 575);
    ok = ok && letters(rg);
    FT_Done_FreeType(lib);
    return ok;
}
