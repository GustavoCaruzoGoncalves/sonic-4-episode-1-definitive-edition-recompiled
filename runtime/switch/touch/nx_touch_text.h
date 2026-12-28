/* Writes the texts of the touch options, and a disc for round corners, into the picture. */
#pragma once
#include "nx_touch.h"
#include <stddef.h>
typedef struct { const void* data; size_t size; } nx_font;
/* rg: NX_TOUCH_ATLAS_W * NX_TOUCH_ATLAS_H * 2 bytes; the images are left alone. fonts: the
 * first one that has a character is used. language: "pt-BR", "pt_BR", "en"... 1: done. */
int nx_touch_text(uint8_t* rg, nx_touch_label labels[NX_L_ROOM], const char* language, const nx_font* fonts, int count);
