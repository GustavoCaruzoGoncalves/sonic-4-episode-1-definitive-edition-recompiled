/* Checks the aspect-ratio rules for every reference resolution. No game files
 * and no GPU needed. */
#include "display_layout.h"
#include "ultrawide.h"
#include "ultrawide_state.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int g_checks, g_failures;
#define CHECK(condition) do { g_checks++; if (!(condition)) { g_failures++; \
    fprintf(stderr, "%s:%d: %s [%dx%d]\n", __FILE__, __LINE__, #condition, g_w, g_h); } } while (0)
static int g_w, g_h;
static int near_f(float a, float b, float tolerance) { return fabsf(a - b) <= tolerance; }

static float placed(dl_move m, float x) { return x * m.scale + m.move; }

static const struct { int w, h; } SIZES[] = {
    { 1024, 768 }, { 1920, 1080 }, { 1920, 1200 }, { 2160, 1080 }, { 2280, 1080 },
    { 2340, 1080 }, { 2400, 1080 }, { 2560, 1080 }, { 3440, 1440 }, { 3840, 1080 },
    { 1280, 720 }, { 1366, 768 },
};

static void check_size(int w, int h)
{
    g_w = w; g_h = h;
    const dl_layout l = dl_compute(w, h, DL_MODE_AUTO, 0, 0);
    const float real = (float)w / (float)h;
    const int wide = real > DL_REF_ASPECT + 0.001f;

    /* Field of view: only wider, and exactly as wide as the display. */
    CHECK(near_f(l.aspect, real < DL_REF_ASPECT ? DL_REF_ASPECT : real, 0.0001f));
    CHECK(near_f(l.widen, l.aspect / DL_REF_ASPECT, 0.0001f));

    /* The picture: whole display when at least 16:9, centred bars below that. */
    CHECK(l.viewport.x >= 0 && l.viewport.y >= 0);
    CHECK(l.viewport.x + l.viewport.w <= w && l.viewport.y + l.viewport.h <= h);
    CHECK(l.viewport.w == w);
    if (wide) CHECK(l.viewport.h == h);
    CHECK(abs(l.viewport.y * 2 + l.viewport.h - h) <= 1);

    /* No deformation: one unit covers as many pixels across as down, through
     * the rendered surface and the final blit alike. */
    const float units_w = DL_REF_H * l.aspect;
    CHECK(near_f((float)l.viewport.w / units_w / ((float)l.viewport.h / DL_REF_H), 1.0f, 0.002f));
    const int surface_w = dl_render_width(1080, l.aspect);
    CHECK((surface_w & 1) == 0);
    CHECK(near_f((float)surface_w / 1080.0f / l.aspect, 1.0f, 0.002f));

    /* 2D: 0..1280 stays in the middle, the picture runs from -extra to 1280+extra. */
    const float lo = -l.ui_extra, hi = DL_REF_W + l.ui_extra;
    CHECK(near_f(hi - lo, units_w, 0.01f));
    const dl_move score = dl_place_sprite(&l, DL_ANCHOR_LEFT, 113, 241, 64, 192);
    const dl_move back  = dl_place_sprite(&l, DL_ANCHOR_RIGHT, 1064, 1224, 560, 592);
    const dl_move menu  = dl_place_sprite(&l, DL_ANCHOR_CENTRE, 433, 847, 168, 232);
    const dl_move strip = dl_place_sprite(&l, DL_ANCHOR_STRETCH, 0, 1280, 609, 657);
    CHECK(score.scale == 1.0f && back.scale == 1.0f && menu.scale == 1.0f);
    CHECK(near_f(placed(score, 113) - lo, 113, 0.01f));
    CHECK(near_f(hi - placed(back, 1224), 1280 - 1224, 0.01f));
    CHECK(near_f(placed(menu, 640), 640, 0.01f));
    CHECK(near_f(placed(strip, 0), lo, 0.01f) && near_f(placed(strip, 1280), hi, 0.01f));

    /* Backdrops leave no gap; whole pictures are enlarged evenly. */
    const dl_move page = dl_place_sprite(&l, DL_ANCHOR_CENTRE, 0, 1280, 0, 720);
    CHECK(near_f(placed(page, 0), lo, 0.01f) && near_f(placed(page, 1280), hi, 0.01f));
    CHECK(near_f(page.scale, page.scale_y, 0.0001f));
    const dl_move half_l = dl_place_sprite(&l, DL_ANCHOR_CENTRE, 0, 640, 54, 118);
    const dl_move half_r = dl_place_sprite(&l, DL_ANCHOR_CENTRE, 640, 1280, 54, 118);
    CHECK(near_f(placed(half_l, 640), placed(half_r, 640), 0.01f));
    CHECK(near_f(placed(half_l, 0), lo, 0.01f) && near_f(placed(half_r, 1280), hi, 0.01f));

    /* The two pieces of the options header keep touching, at the real edge. */
    const dl_move cap  = dl_place_sprite(&l, DL_ANCHOR_NONE, 0, 100, 10, 138);
    const dl_move body = dl_place_sprite(&l, DL_ANCHOR_NONE, 100, 512, 10, 138);
    CHECK(near_f(placed(cap, 0), lo, 0.01f));
    CHECK(near_f(placed(cap, 100), placed(body, 100), 0.01f));

    /* Act title card: the tall blue band hangs from the left edge. */
    const dl_move band = dl_place_sprite(&l, DL_ANCHOR_CENTRE, -24, 488, -192, 808);
    CHECK(near_f(placed(band, -24) - lo, -24, 0.01f));

    /* Scrolling text is outside the picture where it was outside before. */
    const dl_move enter = dl_spread_sprite(&l, 1280, 1894), leave = dl_spread_sprite(&l, -614, 0);
    CHECK(placed(enter, 1280) >= hi - 0.01f && placed(leave, 0) <= lo + 0.01f);

    /* Stage: the wide view never looks past an end, and the camera is only
     * offset near the ends. */
    const float half = 191.8f, map_w = 17920.0f;
    for (float x = half; x <= map_w - half; x += 37.0f) {
        const float near_shift = dl_edge_shift(x, half, l.widen, map_w);
        const float far_shift = dl_parallax_shift(x, half, l.widen, map_w);
        CHECK(x + near_shift - half * l.widen >= -0.01f);
        CHECK(x + near_shift + half * l.widen <= map_w + 0.01f);
        if (x > half * l.widen && x < map_w - half * l.widen) CHECK(near_shift == 0.0f);
        CHECK(fabsf(far_shift) <= half * (l.widen - 1.0f) + 0.01f);
    }
    /* A parallax layer as wide as its slowest scroll allows is covered too. */
    CHECK(near_f(dl_parallax_shift(half, half, l.widen, map_w), half * (l.widen - 1.0f), 0.01f));
    CHECK(near_f(dl_parallax_shift(map_w - half, half, l.widen, map_w), -half * (l.widen - 1.0f), 0.01f));

    /* A layer stands still while the stage does, only moves forward, and the
     * wide view stays inside it. */
    const float layer_w = 3000.0f, half_wide = half * l.widen;
    float before = dl_layer_centre(half, layer_w - half, half_wide, half, l.widen, map_w);
    CHECK(near_f(before, half_wide, 0.01f));
    for (float x = half; x <= map_w - half; x += 7.0f) {
        const float near_shift = dl_edge_shift(x, half, l.widen, map_w);
        const float c = dl_layer_centre(half, layer_w - half, x + near_shift, half, l.widen, map_w);
        if (x < half_wide) CHECK(c == before);
        CHECK(c >= before && c - before < 7.0f);
        CHECK(c >= half_wide - 0.01f && c <= layer_w - half_wide + 0.01f);
        before = c;
    }
    CHECK(dl_layer_centre(half, layer_w - half, 900, half, 1.0f, map_w) ==
          half + (900 - half) / (map_w - 2 * half) * (layer_w - 2 * half));
}

static void check_original_16_9(void)
{
    g_w = 1920; g_h = 1080;
    const dl_layout l = dl_compute(1920, 1080, DL_MODE_AUTO, 80, 80);
    CHECK(l.widen == 1.0f && l.ui_extra == 0.0f && l.ui_inset_l == 0.0f && l.ui_inset_r == 0.0f);
    CHECK(dl_render_width(1080, l.aspect) == 1920 && dl_render_width(720, l.aspect) == 1280);
    for (int anchor = 0; anchor <= 5; anchor++) {
        const dl_move m = dl_place_sprite(&l, anchor, 0, 1280, 0, 720);
        CHECK(m.scale == 1.0f && m.move == 0.0f && m.scale_y == 1.0f);
    }
    CHECK(dl_edge_shift(191.8f, 191.8f, l.widen, 17920) == 0.0f);
    CHECK(dl_parallax_shift(191.8f, 191.8f, l.widen, 17920) == 0.0f);
}

static void check_options(void)
{
    g_w = 2560; g_h = 1080;
    CHECK(dl_mode_parse(NULL) == DL_MODE_AUTO && dl_mode_parse("auto") == DL_MODE_AUTO);
    CHECK(dl_mode_parse("16:9") == DL_MODE_16_9 && dl_mode_parse("4:3") == DL_MODE_4_3);
    CHECK(dl_mode_parse("stretch") == DL_MODE_STRETCH);
    const dl_layout l = dl_compute(2560, 1080, DL_MODE_16_9, 0, 0);
    CHECK(l.widen == 1.0f && l.viewport.w == 1920 && l.viewport.x == 320);
    const dl_layout over = dl_compute(5120, 1080, DL_MODE_AUTO, 0, 0);  /* past 32:9 */
    CHECK(near_f(over.aspect, DL_MAX_ASPECT, 0.0001f) && over.viewport.w == 3840 && over.viewport.x == 640);
    const dl_layout none = dl_compute(0, 0, DL_MODE_AUTO, 0, 0);        /* minimised */
    CHECK(none.widen == 1.0f && near_f(none.aspect, DL_REF_ASPECT, 0.0001f));
}

static void check_cutout(void)
{
    g_w = 2400; g_h = 1080;
    const dl_layout l = dl_compute(2400, 1080, DL_MODE_AUTO, 116, 0);
    const float px = 1080.0f / DL_REF_H;
    CHECK(near_f(l.ui_inset_l, 116.0f / px, 0.01f) && l.ui_inset_r == 0.0f);
    const dl_move ring = dl_place_sprite(&l, DL_ANCHOR_LEFT, 113, 241, 64, 192);
    CHECK((placed(ring, 113) + l.ui_extra) * px >= 116.0f);
    const dl_layout big = dl_compute(2400, 1080, DL_MODE_AUTO, 900, 0);
    CHECK(big.ui_inset_l <= big.ui_extra);                 /* never past 16:9 */
}

/* The host state through a resize sequence like the one of a dragged window. */
static void check_resize(void)
{
    static const int STEPS[][2] = { { 1280, 720 }, { 2560, 1080 }, { 0, 0 }, { 1024, 768 },
                                    { 2400, 1080 }, { 1080, 2400 }, { 1920, 1080 } };
    for (unsigned i = 0; i < sizeof STEPS / sizeof STEPS[0]; i++) {
        const int w = g_w = STEPS[i][0], h = g_h = STEPS[i][1];
        ultrawide_set_output(w, h);
        const dl_layout l = ultrawide_layout();
        ultrawide_set_guest_aspect(l.aspect);
        CHECK(l.widen >= 1.0f && l.aspect <= DL_MAX_ASPECT + 0.001f);
        if (w == 0) continue;
        const dl_rect r = ultrawide_present_rect(w, h);
        CHECK(r.w > 0 && r.h > 0 && r.x + r.w <= w && r.y + r.h <= h);
        CHECK(near_f((float)r.w / (float)r.h / l.aspect, 1.0f, 0.005f));
    }
    CHECK(ultrawide_layout().widen == 1.0f);
}

int main(void)
{
    for (unsigned i = 0; i < sizeof SIZES / sizeof SIZES[0]; i++) check_size(SIZES[i].w, SIZES[i].h);
    check_original_16_9();
    check_options();
    check_cutout();
    check_resize();
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures != 0;
}
