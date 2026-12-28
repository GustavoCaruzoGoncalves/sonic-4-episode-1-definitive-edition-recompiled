/* display_layout.c -- see display_layout.h. */
#include "display_layout.h"

#include <string.h>

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

dl_mode dl_mode_parse(const char* text)
{
    if (!text) return DL_MODE_AUTO;
    if (strstr(text, "4:3")) return DL_MODE_4_3;
    if (strstr(text, "16:9")) return DL_MODE_16_9;
    if (text[0] == 's' || text[0] == 'S') return DL_MODE_STRETCH;
    return DL_MODE_AUTO;
}

dl_rect dl_fit(int out_w, int out_h, float aspect)
{
    dl_rect r = { 0, 0, out_w, out_h };
    if (out_w <= 0 || out_h <= 0 || !(aspect > 0.0f)) return r;
    const double want_w = (double)out_h * aspect;
    /* Half a pixel of tolerance: a size such as 2340x1080 must not grow a
     * one-pixel bar from the rounding of its own aspect. */
    if ((double)out_w > want_w + 0.5) {
        r.w = (int)(want_w + 0.5);
        r.x = (out_w - r.w) / 2;
    } else if ((double)out_w < want_w - 0.5) {
        r.h = (int)((double)out_w / aspect + 0.5);
        if (r.h > out_h) r.h = out_h;
        r.y = (out_h - r.h) / 2;
    }
    return r;
}

dl_layout dl_compute(int out_w, int out_h, dl_mode mode, int cut_l, int cut_r)
{
    dl_layout l;
    memset(&l, 0, sizeof l);
    l.aspect = DL_REF_ASPECT;
    l.widen = 1.0f;
    if (out_w <= 0 || out_h <= 0) return l;

    if (mode == DL_MODE_STRETCH) {
        l.viewport.w = out_w;
        l.viewport.h = out_h;
    } else if (mode == DL_MODE_4_3) {
        l.viewport = dl_fit(out_w, out_h, 4.0f / 3.0f);
    } else {
        /* Narrower than 16:9 keeps the whole original composition and gets
         * bars: cropping would hide HUD, menus and the scene the camera was
         * placed for. */
        if (mode == DL_MODE_AUTO)
            l.aspect = clampf((float)out_w / (float)out_h, DL_REF_ASPECT, DL_MAX_ASPECT);
        l.viewport = dl_fit(out_w, out_h, l.aspect);
    }
    l.widen = l.aspect / DL_REF_ASPECT;
    l.ui_extra = (DL_REF_H * l.aspect - DL_REF_W) * 0.5f;
    if (l.ui_extra < 0.0f) l.ui_extra = 0.0f;

    /* A cutout only matters where it overlaps the picture. */
    if (l.viewport.w > 0) {
        const float to_ref = DL_REF_H * l.aspect / (float)l.viewport.w;
        const int over_l = cut_l - l.viewport.x;
        const int over_r = cut_r - (out_w - l.viewport.x - l.viewport.w);
        /* Never past the original 16:9 position. */
        l.ui_inset_l = clampf((float)over_l * to_ref, 0.0f, l.ui_extra);
        l.ui_inset_r = clampf((float)over_r * to_ref, 0.0f, l.ui_extra);
    }
    return l;
}

int dl_render_width(int h, float aspect)
{
    int w = (int)((float)h * aspect * 0.5f + 0.5f) * 2;
    return w > DL_MAX_RENDER_W ? DL_MAX_RENDER_W : w;
}

float dl_edge_shift(float camera_x, float half_ref, float widen, float map_w)
{
    const float half = half_ref * widen;
    if (!(widen > 1.0f) || map_w <= 0.0f) return 0.0f;
    if (map_w <= 2.0f * half) return 0.0f;       /* smaller than the view */
    return clampf(camera_x, half, map_w - half) - camera_x;
}

float dl_parallax_shift(float camera_x, float half_ref, float widen, float map_w)
{
    const float extra = half_ref * (widen - 1.0f);
    const float travel = map_w - 2.0f * half_ref;
    if (!(extra > 0.0f)) return 0.0f;
    if (!(travel > 0.0f)) return 0.0f;
    return extra * (1.0f - 2.0f * clampf((camera_x - half_ref) / travel, 0.0f, 1.0f));
}

float dl_layer_centre(float first, float last, float picture_x, float half_ref,
                      float widen, float map_w)
{
    const float extra = half_ref * (widen - 1.0f);
    const float travel = map_w - 2.0f * half_ref * widen;
    if (last - first <= 2.0f * extra) return (first + last) * 0.5f;
    if (!(travel > 0.0f)) return (first + last) * 0.5f;
    const float t = clampf((picture_x - half_ref * widen) / travel, 0.0f, 1.0f);
    return first + extra + t * (last - first - 2.0f * extra);
}

dl_move dl_place_sprite(const dl_layout* l, int anchor, float left, float right,
                        float top, float bottom)
{
    const float half = DL_REF_W * 0.5f;
    const dl_move stay = { 1.0f, 0.0f, 1.0f };
    const dl_move stretch = { l->widen, half * (1.0f - l->widen), 1.0f };
    const dl_move cover = { l->widen, half * (1.0f - l->widen), l->widen };
    const dl_move to_left = { 1.0f, -l->ui_extra, 1.0f };
    const dl_move to_right = { 1.0f, l->ui_extra, 1.0f };
    if (l->ui_extra <= 0.0f) return stay;

    const int at_left  = left > -0.5f && left < 0.5f;
    const int at_right = right > DL_REF_W - 0.5f && right < DL_REF_W + 0.5f;
    const int tall     = top <= 0.5f && bottom >= DL_REF_H - 0.5f;

    switch (anchor) {
    case DL_ANCHOR_STRETCH:
        return stretch;
    case DL_ANCHOR_CENTRE:
    case DL_ANCHOR_NONE:
        /* A backdrop: a picture is enlarged evenly, bands and the two halves of
         * a band only grow sideways. */
        if (at_left && at_right) return tall ? cover : stretch;
        if ((at_left && right >= half) || (at_right && left <= half)) return stretch;
        /* A panel as tall as the picture on one side of it, such as the blue
         * band of the act title card, hangs from that side. */
        if (anchor == DL_ANCHOR_NONE || tall) {
            if (left >= half) return to_right;
            if (anchor == DL_ANCHOR_NONE || right <= half) return to_left;
        }
        return stay;
    case DL_ANCHOR_FAR_RIGHT:
        return to_right;
    case DL_ANCHOR_LEFT: {
        dl_move m = to_left;
        m.move += l->ui_inset_l;
        return m;
    }
    case DL_ANCHOR_RIGHT: {
        dl_move m = to_right;
        m.move -= l->ui_inset_r;
        return m;
    }
    default:
        return stay;
    }
}

dl_move dl_spread_sprite(const dl_layout* l, float left, float right)
{
    dl_move m = { 1.0f, 0.0f, 1.0f };
    m.move = ((left + right) * 0.5f - DL_REF_W * 0.5f) * (l->widen - 1.0f);
    return m;
}
