/* auto_graphics.h -- keeps the game at 60 FPS by choosing how large the scene is
 * drawn, and measures how well the machine copes. The renderers feed it GPU times
 * and presents and draw at auto_gfx_height(); it knows nothing about Vulkan. The
 * launcher starts it and reads its report. See docs/AUTO_GRAPHICS_OPTIMIZATION/.
 *
 *   PS3RECOMP_AUTO_RES=1            the height follows the load
 *   PS3RECOMP_AUTO_RES_START=720    height to begin with (and to keep, without AUTO_RES)
 *   PS3RECOMP_AUTO_RES_MIN / _MAX   limits
 *   PS3RECOMP_AUTO_LOAD=85          share of a frame the GPU may use, percent
 *   PS3RECOMP_AUTO_REPORT=<file>    measurements, rewritten every 5 s
 *   PS3RECOMP_AUTO_BENCH=<file>     play this (auto_bench.h), measure it, then quit
 * Without any of them the module does nothing. */
#ifndef SONIC4_AUTO_GRAPHICS_H
#define SONIC4_AUTO_GRAPHICS_H

#ifdef __cplusplus
extern "C" {
#endif

/* ---- controller: pure arithmetic, tested on its own ---- */

#define AUTO_LEVELS_MAX 12
#define AUTO_FRAME_MS   (1001.0 / 60.0)     /* 59.94 Hz */
#define AUTO_LATE_MS    20.0                /* longer than this: a frame was missed */

enum { AUTO_THERMAL_OK, AUTO_THERMAL_WARM, AUTO_THERMAL_HOT };

/* What one window (about a second) looked like. */
typedef struct {
    int    frames, late;
    double gpu_ms;          /* per frame; negative: this GPU gives no times */
    int    disturbed;       /* loading, shader compilation or a change of size inside it */
} auto_window;

typedef struct {
    int    height[AUTO_LEVELS_MAX], n;      /* ascending */
    int    cur, thermal, ceiling;           /* ceiling: highest level heat allows now */
    double load;                            /* 0..1 */
    int    pressed, calm;                   /* windows in a row */
    int    hold, since_raise;               /* windows to wait before going up; since the last time */
    int    since_heat;
} auto_control;

void auto_control_init(auto_control* c, int start, int min, int max, double load);
/* One window later. Returns the height to use from now on. */
int  auto_control_step(auto_control* c, const auto_window* w);

/* ---- frame time statistics ---- */

#define AUTO_BINS 2000                      /* 0.1 ms each; the last one takes the rest */
typedef struct { unsigned bin[AUTO_BINS]; unsigned n; double sum, max; } auto_hist;
void   auto_hist_add(auto_hist* h, double ms);
double auto_hist_percentile(const auto_hist* h, double p);      /* p in 0..1 */
double auto_hist_low_fps(const auto_hist* h, double worst);     /* FPS of the worst share */

/* What keeps the frames from 60 FPS. */
enum { AUTO_NONE, AUTO_GPU, AUTO_CPU, AUTO_MEMORY, AUTO_SHADERS, AUTO_UNKNOWN, AUTO_DISPLAY };
typedef struct {
    double late_share;      /* of the frames */
    double gpu_load;        /* 0..1; negative: unknown */
    double shader_share;    /* of the late frames, with pipelines compiled in them */
    double fault_rate;      /* pages read back from storage per second */
    double p50_ms, p95_ms;  /* frame times */
} auto_evidence;
int auto_bottleneck(const auto_evidence* e);
const char* auto_bottleneck_name(int which);

/* ---- what the renderers call ---- */

/* Height to draw the scene at, 0: as configured. Changes only inside
 * auto_gfx_presented, so one frame sees one value. */
int  auto_gfx_height(void);
/* GPU times are wanted (then auto_gfx_gpu_time is called with them). */
int  auto_gfx_wants_gpu_time(void);
void auto_gfx_gpu_time(double ms);
/* A pipeline was built on the drawing thread, which waited for it. */
void auto_gfx_compiled(double ms);
/* A frame was handed to the display. `step`: the game's frame counter. */
void auto_gfx_presented(double now_s, unsigned step);
/* The benchmark is over: the game may close. */
int  auto_gfx_finished(void);
/* From the system: AUTO_THERMAL_*; any thread. */
void auto_gfx_set_thermal(int state);
void auto_gfx_set_power_save(int on);

#ifdef __cplusplus
}
#endif
#endif
