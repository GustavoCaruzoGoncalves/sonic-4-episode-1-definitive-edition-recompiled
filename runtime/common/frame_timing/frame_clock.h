/* frame_clock.h -- fixed-step clock for the game simulation, and the present
 * rate. Pure arithmetic on caller-supplied nanoseconds: no threads, no guest
 * memory, so it is tested on its own. See docs/FRAME_TIMING.md. */
#ifndef SONIC4_FRAME_CLOCK_H
#define SONIC4_FRAME_CLOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The console's 59.94 Hz: 1001/60000 s. */
#define FRAME_CLOCK_BASE_NS   (1000000000ull * 1001ull / 60000ull)
/* Late ticks that are still run back to back. More than this is dropped (and
 * counted), so an overloaded machine cannot fall ever further behind. */
#define FRAME_CLOCK_MAX_LATE  5u
/* A gap this long is loading or a suspended app, not a slow frame: restart. */
#define FRAME_CLOCK_STALL     30u
/* Ticks are pulled towards this long before a completed swap, so a finished
 * list is always there when the draw thread looks for one. */
#define FRAME_CLOCK_LEAD_NS   2000000ll
/* Largest phase correction per tick (0.6 % of a tick). */
#define FRAME_CLOCK_SLEW_NS   100000ll

typedef struct {
    uint64_t next_ns;    /* when the coming tick is due */
    int      started;
    uint64_t ticks, late_ticks, dropped, stalls;
} frame_clock;

/* Advance to the next tick. Returns the nanoseconds to wait before running it;
 * 0 means it is already due and must run now, with the normal step. */
uint64_t frame_clock_advance(frame_clock* c, uint64_t now_ns, uint64_t period_ns);

/* Nudge the phase of the coming tick towards a swap that completed at swap_ns.
 * Does nothing unless a tick is a whole number of present periods. */
void frame_clock_align(frame_clock* c, uint64_t swap_ns, uint64_t period_ns, uint64_t present_ns);

/* Frames per second to present, from PS3RECOMP_FPS_LIMIT. 0 is unlimited;
 * other numbers are held to 30..1000; missing or invalid text gives 60. */
#define FRAME_CLOCK_UNLIMITED 0u
unsigned frame_clock_parse_fps(const char* text);
/* The limit on a display of display_hz (0: unknown, no change). */
unsigned frame_clock_cap_fps(unsigned fps, unsigned display_hz);
/* Both of the above from the environment, read once, or 60 while a higher limit
 * cannot be kept (below). PS3RECOMP_DISPLAY_HZ is set by the Android activity. */
unsigned frame_clock_present_fps(void);
/* The player changed the limit while the game runs. */
void     frame_clock_set_present_fps(unsigned fps);

/* The game makes 59.94 images a second; above that the same image is drawn
 * again. On a device that cannot keep up with a higher limit, that work only
 * makes images arrive 8 and 24 ms apart in turns: the FPS counter says 60 and
 * the game looks as if it stutters. So a limit that is missed for
 * FRAME_CLOCK_MISSES half seconds gives way to 60 for a while, longer each time
 * it is missed again. */
#define FRAME_CLOCK_MISSES    4u
#define FRAME_CLOCK_HOLD_NS   15000000000ull
#define FRAME_CLOCK_HOLD_MAX  240000000000ull
typedef struct {
    uint64_t window_ns, until_ns, hold_ns, good_ns;
    unsigned swaps, misses, limit;
} frame_governor;
/* One completed swap, with the player's limit. Returns the limit to present at. */
unsigned frame_governor_swap(frame_governor* g, uint64_t now_ns, unsigned limit);
/* The same for the running game: frame_clock_present_fps() follows it. */
void     frame_clock_swapped(uint64_t now_ns);
int      frame_clock_held(void);
/* Present period on the console's scale: 60 -> 59.94 Hz, 120 -> 119.88 Hz.
 * 0 when unlimited. */
uint64_t frame_clock_present_ns(unsigned fps);
/* How often a frame is shown when that is on a clock of its own: the limit's
 * period plus the "extra frame wait" (PS3_FRAME_WAIT, ms). 0 when frames follow
 * the 59.94 Hz edges (60 FPS and no wait) or are not limited at all. The video
 * edges and the simulation keep their own clocks either way. */
uint64_t frame_clock_present_period(unsigned fps, int extra_ms);

/* Edge clock for presents at a rate other than 60. Returns 1 when one is due; edges
 * that were missed are skipped, because a present carries no game time. */
int      frame_clock_present_due(uint64_t* next_ns, uint64_t now_ns, uint64_t present_ns);

#ifdef __cplusplus
}
#endif
#endif
