#ifndef PS3_PERF_OVERLAY_H
#define PS3_PERF_OVERLAY_H

/* Shared present-time metrics. Recording a frame is a ring-buffer store.
 * System samples run only while the overlay is enabled, and at most a few
 * times a second. Unavailable readings stay as the text "N/A". */

void perf_overlay_note_frame(double dt_sec);
void perf_overlay_set_gpu(const char* name, unsigned api_version);
void perf_overlay_set_present(int swap_w, int swap_h, int game_w, int game_h, int present_mode);
void perf_overlay_toggle(void);
void perf_overlay_set_enabled(int on);
int perf_overlay_enabled(void);
/* 1 when the overlay should be drawn into the swapchain (Windows, or Android
 * if PS3RECOMP_OVERLAY_IN_FRAME=1). The Android view reads the same text. */
int perf_overlay_draw_in_frame(void);
int perf_overlay_text(char* out, int cap);
/* Hundredths of a millisecond, oldest first. Returns the count written. */
int perf_overlay_graph(int* ms_x100, int n);
/* RGBA8, tightly packed. Returns 1 when the pixels were rewritten. */
int perf_overlay_raster(unsigned char* rgba, int w, int h);

#endif
