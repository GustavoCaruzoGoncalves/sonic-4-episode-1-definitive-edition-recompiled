/* display_layout.h -- the one place that turns a host output size into the
 * picture Sonic 4 Episode I should draw. Pure arithmetic: no graphics API, no
 * guest memory, no globals. Shared by the Linux, Windows and Android runtimes.
 *
 * Five sizes are kept apart on purpose:
 *   output      the drawable the OS gave us (window, monitor, Android surface)
 *   reference   the picture the game was authored for, 1280x720 (16:9)
 *   render      the guest colour surface, reference height, output aspect
 *   viewport    where the picture lands inside the output
 *   safe area   the part of the picture HUD anchors may use (display cutouts)
 */
#ifndef SONIC4_DISPLAY_LAYOUT_H
#define SONIC4_DISPLAY_LAYOUT_H

#ifdef __cplusplus
extern "C" {
#endif

#define DL_REF_W 1280.0f
#define DL_REF_H 720.0f
#define DL_REF_ASPECT (16.0f / 9.0f)
/* 32:9. RSX surfaces end at 4096 pixels, which is 3840x1080 at this aspect. */
#define DL_MAX_ASPECT (32.0f / 9.0f)
#define DL_MAX_RENDER_W 4096

typedef enum dl_mode {
    DL_MODE_AUTO = 0,     /* fill the output; wider than 16:9 shows more scene */
    DL_MODE_4_3,          /* the existing fixed-box choices keep their meaning */
    DL_MODE_16_9,
    DL_MODE_STRETCH
} dl_mode;

typedef struct dl_rect { int x, y, w, h; } dl_rect;

typedef struct dl_layout {
    float   aspect;       /* of the picture the game draws, 16:9 .. 32:9      */
    float   widen;        /* aspect / 16:9, 1.0 for the original picture      */
    float   ui_extra;     /* reference pixels gained on EACH side             */
    float   ui_inset_l;   /* reference pixels a left anchor must stay inside  */
    float   ui_inset_r;
    dl_rect viewport;     /* output pixels                                    */
} dl_layout;

dl_mode dl_mode_parse(const char* text);

/* cut_l / cut_r: output pixels hidden by a display cutout on each side. */
dl_layout dl_compute(int out_w, int out_h, dl_mode mode, int cut_l, int cut_r);

/* Even width of a render surface of height `h` for `aspect`. */
int dl_render_width(int h, float aspect);

/* Largest centred box of `aspect` inside the output. */
dl_rect dl_fit(int out_w, int out_h, float aspect);

/* World-space sideways move of the picture that keeps it inside [0, map_w].
 * `camera_x` and `half_ref` are the game's own camera and 16:9 half width; the
 * game camera itself is never changed. 0 whenever nothing outside would show. */
float dl_edge_shift(float camera_x, float half_ref, float widen, float map_w);

/* The same for a parallax layer: runs linearly from +extra at the left end of
 * the stage to -extra at the right end, so layers authored to cover a 16:9
 * camera still cover the wider one at both ends. */
float dl_parallax_shift(float camera_x, float half_ref, float widen, float map_w);

/* Centre of the wider picture on a parallax layer, by the rule the game itself
 * uses for the 16:9 one: from one end of the layer to the other while the
 * picture goes from one end of the stage to the other. `first` and `last` are
 * the game's 16:9 centres at both ends; `picture_x` is camera_x plus
 * dl_edge_shift(). While the picture is held at a stage end, so is the layer. */
float dl_layer_centre(float first, float last, float picture_x, float half_ref,
                      float widen, float map_w);

/* How the game attaches a 2D sprite; values are the game's own. */
typedef enum {
    DL_ANCHOR_STRETCH = 0,    /* spans the picture              */
    DL_ANCHOR_CENTRE = 1,
    DL_ANCHOR_NONE = 2,       /* measured from the left edge     */
    DL_ANCHOR_FAR_RIGHT = 3,  /* the same from the right edge    */
    DL_ANCHOR_LEFT = 4,
    DL_ANCHOR_RIGHT = 5
} dl_anchor;

/* x' = x * scale + move, in reference units (0..1280 is the 16:9 picture), and
 * y is scaled by scale_y around the middle of the picture. */
typedef struct { float scale, move, scale_y; } dl_move;

/* Where a sprite the game placed at left..right, top..bottom for 16:9 goes. */
dl_move dl_place_sprite(const dl_layout* l, int anchor, float left, float right,
                        float top, float bottom);

/* The same for a sprite that travels across the whole picture or marks a spot
 * on a picture that was enlarged: its centre is spread, its size is kept. */
dl_move dl_spread_sprite(const dl_layout* l, float left, float right);

#ifdef __cplusplus
}
#endif
#endif
