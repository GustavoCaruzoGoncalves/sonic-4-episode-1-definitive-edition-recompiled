/* Draws the options as nx_touch_vk.c would, in software: OUT/<language>.ppm. */
#include "nx_touch_text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t atlas[NX_TOUCH_ATLAS_W * NX_TOUCH_ATLAS_H * 2], screen[1280 * 720 * 3];
static void draw(void)
{
    static nx_touch_sprite l[192];
    const int n = nx_touch_sprites(l, 192);
    for (int i = 0; i < n; ++i) {
        const nx_touch_sprite* q = &l[i];
        const int own = q->image == NX_TOUCH_PIECE;
        const float u = own ? q->u : (float)(q->image % 3 * 256), v = own ? q->v : (float)(q->image / 3 * 256), uw = own ? q->uw : 256, vh = own ? q->vh : 256;
        for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) {
            const float a = ((float)x + 0.5f - q->x) / q->w + 0.5f, b = ((float)y + 0.5f - q->y) / q->h + 0.5f;
            if (a < 0 || a >= 1 || b < 0 || b >= 1) continue;
            const uint8_t* t = atlas + ((size_t)(v + b * vh) * NX_TOUCH_ATLAS_W + (size_t)(u + a * uw)) * 2;
            uint8_t* d = screen + (y * 1280 + x) * 3;
            const int rgb[3] = { q->r, q->g, q->b };
            for (int k = 0; k < 3; ++k) d[k] = (uint8_t)((rgb[k] * t[0] / 255 * q->a + d[k] * (255 - t[1] * q->a / 255)) / 255);
        }
    }
}
int main(int argc, char** argv)
{
    static const char* const codes[] = { "en", "pt-BR", "pt_PT", "de", "es", "fr", "it", "ja", "ko", "nl", "pl", "ru", "tr", "uk", "zh-CN", "zh-TW", "xx" };
    static uint8_t icons[NX_TOUCH_ICONS * NX_TOUCH_ICONS * 2];
    char path[600];
    nx_font fonts[6]; int n = 0;
    snprintf(path, sizeof path, "%s/atlas.bin", argv[1]);
    FILE* f = fopen(path, "rb"); if (!f || fread(icons, sizeof icons, 1, f) != 1) return 2; fclose(f);
    for (int i = 2; i < argc && n < 6; ++i) {
        f = fopen(argv[i], "rb"); if (!f) continue;
        fseek(f, 0, SEEK_END); fonts[n].size = (size_t)ftell(f); rewind(f);
        void* d = malloc(fonts[n].size); if (fread(d, fonts[n].size, 1, f) == 1) fonts[n++].data = d; fclose(f);
    }
    for (unsigned i = 0; i < sizeof codes / sizeof *codes; ++i) {
        nx_touch_label labels[NX_L_ROOM] = { 0 };
        memset(atlas, 0, sizeof atlas);
        for (int y = 0; y < NX_TOUCH_ICONS; ++y) memcpy(atlas + y * NX_TOUCH_ATLAS_W * 2, icons + y * NX_TOUCH_ICONS * 2, NX_TOUCH_ICONS * 2);
        if (!nx_touch_text(atlas, labels, codes[i], fonts, n)) { printf("%s: does not fit\n", codes[i]); return 1; }
        nx_touch_labels(labels);
        nx_touch_config c; nx_touch_defaults(&c); nx_touch_start(&c);
        nx_touch_input in = { .available = 1, .ms = 1000 };
        nx_touch_update(&in);
        for (int y = 0; y < 720; ++y) for (int x = 0; x < 1280; ++x) { uint8_t* d = screen + (y * 1280 + x) * 3; d[0] = 60; d[1] = (uint8_t)(120 + y / 8); d[2] = 200; }
        if (codes[i][0] != 'x') { in.fingers = 1; in.finger[0] = (nx_finger){ 1, 50, 80 }; in.ms += 16; nx_touch_update(&in); in.fingers = 0; in.ms += 16; nx_touch_update(&in); }
        in.ms += 16; nx_touch_update(&in);
        draw();
        snprintf(path, sizeof path, "%s/%s.ppm", argv[1], codes[i]);
        f = fopen(path, "wb"); fprintf(f, "P6 1280 720 255\n"); fwrite(screen, sizeof screen, 1, f); fclose(f);
    }
    printf("%u pictures\n", (unsigned)(sizeof codes / sizeof *codes));
    return 0;
}
