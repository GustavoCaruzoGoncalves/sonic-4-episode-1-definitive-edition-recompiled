/* perf_overlay.h -- what the runtimes call. Everything slow (settings file,
 * sensors, drawing text) happens on the overlay's own thread; the calls here are
 * safe from any thread and never wait for it. See docs/PERFORMANCE_OVERLAY.md. */
#ifndef SONIC4_PERF_OVERLAY_H
#define SONIC4_PERF_OVERLAY_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Settings file, shared with the launcher; PS3RECOMP_OVERLAY_CONFIG names it.
 * Without it the overlay starts hidden, or shown with PS3RECOMP_OVERLAY=1. */
void perf_overlay_start(void);         /* also done by the first call below */

int  perf_overlay_visible(void);       /* there is a picture: the panel, or the quick menu over the game */
int  perf_overlay_enabled(void);       /* the panel itself */
/* How far down the panel reaches in the top right corner, in output pixels; 0 when it is not there. */
int  perf_overlay_top_right(void);
int  perf_overlay_toggle(void);        /* returns the new state and saves it */
/* The settings file was just written by this program: read it now, whatever its size and time say. */
void perf_overlay_settings_changed(void);
/* A key went down (perf_panel.h codes). 1 when it was the shortcut. */
int  perf_overlay_key(int key, int mods);

/* Whether the two-finger double tap is on (Android). */
int  perf_overlay_gesture(void);

/* A frame was handed to the display successfully. */
void perf_overlay_presented(void);
/* The window: size of the image shown, size the game renders at, refresh rate (0: unknown). */
void perf_overlay_set_output(int width, int height, int render_width, int render_height, float hz);
void perf_overlay_set_gpu(uint32_t vendor, uint32_t device);
/* Megabytes of video memory in use, or a negative number. Called on the overlay's thread. */
void perf_overlay_set_vram_source(float (*megabytes)(void));

/* GPU load from the renderer's own timestamps, where the system hides it. */
int  perf_overlay_wants_gpu_time(void);
void perf_overlay_add_gpu_time(double milliseconds);

/* Phones: pixels to keep clear at the left and right edges, and beside the
 * buttons in the two top corners; battery temperature. */
void perf_overlay_set_insets(int left, int right, int top_left, int top_right);
void perf_overlay_set_battery(float celsius);

/* The finished picture. Returns 0 when there is nothing to draw on an output of
 * this size (width 0: of any size), or when the overlay is just swapping pictures (keep the last one).
 * Every successful call is followed by perf_overlay_release. */
typedef struct {
    const uint8_t* rgba;               /* premultiplied, tightly packed */
    int x, y, w, h;                    /* where it goes, from the top left */
    unsigned version;                  /* changes with the pixels */
    int out_w, out_h;                  /* the output it was laid out for */
} perf_picture;
int  perf_overlay_acquire(int width, int height, perf_picture* p);
void perf_overlay_release(void);

#ifdef __cplusplus
}
#endif
#endif
