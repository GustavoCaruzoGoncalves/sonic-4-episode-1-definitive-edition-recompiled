/* perf_panel.h -- what the performance overlay looks like: its settings file,
 * its layout and its pixels. Plain C with no platform code, so the runtimes and
 * the launcher's preview draw with the same source. See docs/PERFORMANCE_OVERLAY.md. */
#ifndef SONIC4_PERF_PANEL_H
#define SONIC4_PERF_PANEL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { PERF_LAYOUT_COMPACT, PERF_LAYOUT_EXPANDED };
enum { PERF_TOP_LEFT, PERF_TOP_RIGHT, PERF_BOTTOM_LEFT, PERF_BOTTOM_RIGHT };

/* Bits of perf_settings.metrics; the names in the file are in perf_panel.c. */
enum {
    PERF_M_FPS       = 1u << 0,
    PERF_M_FRAMETIME = 1u << 1,
    PERF_M_STATS     = 1u << 2,   /* minimum, average, maximum */
    PERF_M_GRAPH     = 1u << 3,
    PERF_M_CPU       = 1u << 4,
    PERF_M_GPU       = 1u << 5,
    PERF_M_RAM       = 1u << 6,
    PERF_M_VRAM      = 1u << 7,
    PERF_M_TEMPS     = 1u << 8,
    PERF_M_RES       = 1u << 9,
    PERF_M_LIMIT     = 1u << 10,
    PERF_M_REFRESH   = 1u << 11,
    PERF_M_ALL       = (1u << 12) - 1u
};

enum { PERF_MOD_CTRL = 1, PERF_MOD_SHIFT = 2, PERF_MOD_ALT = 4 };
/* Key codes: 'A'..'Z' and '0'..'9' as themselves, then: */
enum {
    PERF_KEY_NONE = 0,
    PERF_KEY_F1 = 0x100,          /* F1..F12 are consecutive */
    PERF_KEY_INSERT = 0x120, PERF_KEY_DELETE, PERF_KEY_HOME, PERF_KEY_END,
    PERF_KEY_PAGEUP, PERF_KEY_PAGEDOWN
};

/* Colours are 0xRRGGBB. */
typedef struct {
    int enabled, layout, corner;
    int show_unavailable;         /* "N/A" instead of leaving the row out */
    int gesture;                  /* Android: two-finger double tap */
    float scale;                  /* 0.5 .. 2.0, on top of the automatic size */
    float opacity;                /* 0 .. 1, background only */
    uint32_t metrics;
    uint32_t color_text, color_background, color_fps, color_cpu, color_gpu, color_memory;
    int key, mods;
} perf_settings;

/* A reading below zero is not a number: */
#define PERF_NA      (-1.0f)      /* this machine does not offer it */
#define PERF_PENDING (-2.0f)      /* the first sample is still coming */

enum { PERF_GRAPH_FRAMES = 240 };
typedef struct {
    float fps, frame_ms, fps_min, fps_avg, fps_max;
    float graph[PERF_GRAPH_FRAMES];   /* milliseconds, oldest first */
    int   graph_count;
    float target_ms;              /* the frame time being aimed for */
    float cpu, gpu;               /* percent */
    float cpu_c, gpu_c, battery_c;
    float ram_mb, vram_mb;
    int   render_w, render_h, output_w, output_h;
    int   fps_limit;              /* 0 is unlimited */
    float refresh_hz;
} perf_values;

void perf_settings_default(perf_settings* s);
/* Reads "key = value" lines over the defaults. Unknown keys and bad values are ignored. */
void perf_settings_parse(perf_settings* s, const char* text);
/* "Ctrl+Shift+F9" to key and modifiers; 0 when it is not a usable shortcut. */
int  perf_hotkey_parse(const char* text, int* key, int* mods);

/* Text height in pixels for a w x h output. density is pixels per dp on phones, else 0. */
float perf_panel_text_px(const perf_settings* s, int w, int h, float density);
/* Size of the panel, never wider than max_w. The same settings and the same set of
 * available readings always give the same size, whatever the numbers are. */
void perf_panel_measure(const perf_settings* s, const perf_values* v, float text_px, int max_w,
                        int* out_w, int* out_h);
/* Draws into w x h premultiplied RGBA8, tightly packed. One thread at a time. */
void perf_panel_draw(const perf_settings* s, const perf_values* v, float text_px, int max_w,
                     uint8_t* rgba, int w, int h);

#ifdef __cplusplus
}
#endif
#endif
