/* From the player's table of the console's controllers (pad_map.h) to the icons of the buttons
 * that do each thing. */
#pragma once
#include "glyphs.h"
#include "pad_map.h"
#ifdef __cplusplus
extern "C" {
#endif
/* printed: the icons are Nintendo's, so what counts is what is printed on the button; otherwise
 * where it is as the player holds it. Returns the GBODY_* for glyph_set_map, or -1. */
int glyph_map_of_profile(const pad_profile* p, int kind, int printed, glyph_map out);
/* The icons for a kind of controller; lite: the handheld controls have a one-piece d-pad. */
int glyph_set_of_kind(int kind, int lite);
#ifdef __cplusplus
}
#endif
