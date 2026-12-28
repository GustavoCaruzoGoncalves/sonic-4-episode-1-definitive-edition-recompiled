/* Boxes and text as sprites of the picture the touch controls already use. */
#pragma once
#include "nx_touch.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { unsigned code; uint16_t u, v, w, h; short left, top, advance; } nx_glyph;   /* pixels at NX_GLYPH_PX */
enum { NX_GLYPH_PX = 32, NX_GLYPH_ROOM = 700 };
typedef struct { nx_touch_sprite* to; int count, room; } nx_draw;
typedef struct { float x, y, w, h; } nx_area;
void  nx_draw_glyphs(const nx_glyph* sorted, int count);        /* before any text; they stay where they are */
void  nx_draw_box(nx_draw* d, nx_area b, float r, unsigned rgb, int a);
float nx_draw_width(const char* t, float px);
float nx_draw_text(nx_draw* d, const char* t, float x, float middle, float px, float limit, unsigned rgb);   /* smaller if it would pass limit; returns its end */
void  nx_draw_centred(nx_draw* d, const char* t, nx_area b, float px, unsigned rgb);
unsigned nx_utf8(const char** p);
#ifdef __cplusplus
}
#endif
